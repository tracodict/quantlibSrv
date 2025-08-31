// Minimal RESTful pricing service using Boost.Beast and QuantLib
// Provides endpoints to register market data, instruments, and request pricing.
// NOTE: This is a simplified example for demonstration; production code needs
// concurrency control, persistence, validation, logging, error handling, etc.

#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/version.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/dispatch.hpp>
#include <boost/asio/strand.hpp>
#include <boost/config.hpp>

#include <ql/quantlib.hpp>

#include <boost/property_tree/ptree.hpp>
#include <boost/property_tree/json_parser.hpp>

#include "mc_scripted_barrier.hpp"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <sstream>
#include <mutex>
#include <stdexcept>
#include <chrono>

namespace beast = boost::beast;     // from <boost/beast.hpp>
namespace http = beast::http;       // from <boost/beast/http.hpp>
namespace net = boost::asio;        // from <boost/asio.hpp>
using tcp = net::ip::tcp;           // from <boost/asio/ip/tcp.hpp>
using namespace QuantLib;

struct YieldCurveData { Handle<YieldTermStructure> curve; };
struct DividendCurveData { Handle<YieldTermStructure> curve; };
struct VolData { Handle<BlackVolTermStructure> vol; };

struct InstrumentData {
    std::string id;
    Option::Type optionType{Option::Call};
    Real underlying{0.0};
    Real strike{0.0};
    Date maturity;
    std::string yieldCurveId;
    std::string dividendCurveId;
    std::string volId;
};

struct ScriptedBarrierInstrument : InstrumentData {
    bool scripted = false; // marker
    Real upMult{0.0};
    Real downMult{0.0};
    Size paths{0};
    Size observations{0};
    std::string script; // lua code
};

class PricingStore {
  public:
    std::unordered_map<std::string, YieldCurveData> yieldCurves;
    std::unordered_map<std::string, DividendCurveData> dividendCurves;
    std::unordered_map<std::string, VolData> vols;
    std::unordered_map<std::string, InstrumentData> instruments;
    std::mutex mtx;
} store;

static Date parseDate(const std::string& s) {
    // Expect YYYY-MM-DD
    Integer y = std::stoi(s.substr(0,4));
    Integer m = std::stoi(s.substr(5,2));
    Integer d = std::stoi(s.substr(8,2));
    return Date(d, static_cast<Month>(m), y);
}

std::string jsonError(const std::string& msg) {
    std::ostringstream oss; oss << "{\"error\":\"" << msg << "\"}"; return oss.str();
}

std::string handlePost(const std::string& target, const std::string& body) {
    using boost::property_tree::ptree;
    std::istringstream iss(body);
    ptree pt; try { read_json(iss, pt); } catch(const std::exception& e) { return jsonError(std::string("invalid JSON: ")+ e.what()); }

    std::lock_guard<std::mutex> lock(store.mtx);

    if (target == "/api/v1/curves") {
        auto id = pt.get<std::string>("id");
        auto type = pt.get<std::string>("type");
        Real rate = pt.get<double>("rate");
        auto dayCounterStr = pt.get<std::string>("dayCounter", "Actual365Fixed");
        DayCounter dc = Actual365Fixed();
        Date settlement = parseDate(pt.get<std::string>("settlementDate"));
        auto curve = Handle<YieldTermStructure>(ext::make_shared<FlatForward>(settlement, rate, dc));
        if (type == "yield") {
            store.yieldCurves[id] = {curve};
        } else if (type == "dividend") {
            store.dividendCurves[id] = {curve};
        } else {
            return jsonError("unknown curve type");
        }
        return std::string("{\"status\":\"ok\"}");
    }
    if (target == "/api/v1/vols") {
        auto id = pt.get<std::string>("id");
        Real vol = pt.get<double>("volatility");
        Date settlement = parseDate(pt.get<std::string>("settlementDate"));
        Calendar cal = TARGET();
        DayCounter dc = Actual365Fixed();
        auto volHandle = Handle<BlackVolTermStructure>(ext::make_shared<BlackConstantVol>(settlement, cal, vol, dc));
        store.vols[id] = {volHandle};
        return std::string("{\"status\":\"ok\"}");
    }
    if (target == "/api/v1/instruments") {
        InstrumentData instData;
        instData.id = pt.get<std::string>("id");
        std::string optType = pt.get<std::string>("optionType", "Call");
        if(optType == "Call") instData.optionType = Option::Call; else if(optType == "Put") instData.optionType = Option::Put; else return jsonError("invalid optionType");
        instData.underlying = pt.get<double>("underlying");
        instData.strike = pt.get<double>("strike");
        instData.maturity = parseDate(pt.get<std::string>("maturity"));
        instData.yieldCurveId = pt.get<std::string>("yieldCurveId");
        instData.dividendCurveId = pt.get<std::string>("dividendCurveId");
        instData.volId = pt.get<std::string>("volId");
        store.instruments[instData.id] = instData;
        return std::string("{\"status\":\"ok\"}");
    }
    if (target == "/api/v1/price") {
        auto instId = pt.get<std::string>("instrumentId");
        auto model = pt.get<std::string>("model", "Analytic");
        auto it = store.instruments.find(instId);
        if (it == store.instruments.end()) return jsonError("instrument not found");
        const InstrumentData& inst = it->second;
        auto ycIt = store.yieldCurves.find(inst.yieldCurveId);
        if (ycIt == store.yieldCurves.end()) return jsonError("yield curve not found");
        auto dcIt = store.dividendCurves.find(inst.dividendCurveId);
        if (dcIt == store.dividendCurves.end()) return jsonError("dividend curve not found");
        auto volIt = store.vols.find(inst.volId);
        if (volIt == store.vols.end()) return jsonError("vol surface not found");

        Settings::instance().evaluationDate() = ycIt->second.curve->referenceDate();
        Handle<Quote> underlying(ext::make_shared<SimpleQuote>(inst.underlying));
        auto process = ext::make_shared<BlackScholesMertonProcess>(underlying,
            dcIt->second.curve, ycIt->second.curve, volIt->second.vol);

#ifdef HAVE_LUA
        if (model == "ScriptedBarrier") {
            Real upMult = pt.get<double>("upMult");
            Real downMult = pt.get<double>("downMult");
            Size paths = pt.get<size_t>("paths", 50000);
            Size observations = pt.get<size_t>("observations", 7);
            std::string script = pt.get<std::string>("script");
            qlscript::ScriptedBarrierConfig cfg(inst.strike, upMult, downMult, paths, observations, script);
            Real mc = qlscript::priceScriptedBarrier(*process, inst.maturity, cfg, inst.optionType);
            std::ostringstream o2; o2.setf(std::ios::fixed); o2.precision(10);
            o2 << "{\"instrumentId\":\""<<inst.id<<"\",\"npv\":"<<mc<<",\"method\":\"ScriptedBarrierMC\"}";
            return o2.str();
        }
#else
    if (model == "ScriptedBarrier") return jsonError("Lua not enabled (install liblua5.3-dev before configuring CMake)");
#endif

        // Default analytic pricing
        auto payoff = ext::make_shared<PlainVanillaPayoff>(inst.optionType, inst.strike);
        auto exercise = ext::make_shared<EuropeanExercise>(inst.maturity);
        VanillaOption opt(payoff, exercise);
        opt.setPricingEngine(ext::make_shared<AnalyticEuropeanEngine>(process));
        Real npv = opt.NPV();
        Real delta = 0.0, gamma = 0.0, vega = 0.0;
        try { delta = opt.delta(); } catch(...) {}
        try { gamma = opt.gamma(); } catch(...) {}
        try { vega = opt.vega(); } catch(...) {}
        std::ostringstream oss; oss.setf(std::ios::fixed); oss.precision(10);
        oss << "{\"instrumentId\":\""<<inst.id<<"\",\"npv\":"<<npv
            <<",\"delta\":"<<delta<<",\"gamma\":"<<gamma<<",\"vega\":"<<vega<<"}";
        return oss.str();
    }
    return jsonError("unknown endpoint");
}

template<class Body, class Allocator, class Send>
void handleRequest(beast::string_view doc_root,
                   http::request<Body, http::basic_fields<Allocator>>&& req,
                   Send&& send) {
    boost::ignore_unused(doc_root);
    if (req.method() == http::verb::post) {
        std::string responseBody = handlePost(std::string(req.target()), std::string(req.body()));
        http::response<http::string_body> res{http::status::ok, req.version()};
        res.set(http::field::content_type, "application/json");
        res.keep_alive(req.keep_alive());
        res.body() = responseBody;
        res.prepare_payload();
        send(std::move(res));
    } else {
        http::response<http::string_body> res{http::status::bad_request, req.version()};
        res.set(http::field::content_type, "application/json");
        res.body() = jsonError("only POST supported in this demo");
        res.prepare_payload();
        send(std::move(res));
    }
}

// Report a failure
void fail(beast::error_code ec, char const* what) {
    std::cerr << what << ": " << ec.message() << "\n";
}

// Handles an HTTP server connection
class session : public std::enable_shared_from_this<session> {
    struct send_lambda {
        session& self;
        explicit send_lambda(session& self) : self(self) {}
        template<bool isRequest, class Body, class Fields>
        void operator()(http::message<isRequest, Body, Fields>&& msg) const {
            auto sp = std::make_shared<http::message<isRequest, Body, Fields>>(std::move(msg));
            self.res_ = sp;
            http::async_write(self.stream_, *sp,
                beast::bind_front_handler(&session::onWrite, self.shared_from_this(), sp->need_eof()));
        }
    };

    beast::tcp_stream stream_;
    beast::flat_buffer buffer_;
    http::request<http::string_body> req_;
    std::shared_ptr<void> res_;
    send_lambda lambda_;
    std::string doc_root_;

  public:
    session(tcp::socket&& socket, std::string const& doc_root)
        : stream_(std::move(socket)), lambda_(*this), doc_root_(doc_root) {}

    void run() { net::dispatch(stream_.get_executor(), beast::bind_front_handler(&session::doRead, shared_from_this())); }
    void doRead() {
        req_ = {};
        stream_.expires_after(std::chrono::seconds(30));
        http::async_read(stream_, buffer_, req_, beast::bind_front_handler(&session::onRead, shared_from_this()));
    }
    void onRead(beast::error_code ec, std::size_t bytes_transferred) {
        boost::ignore_unused(bytes_transferred);
    if (ec == http::error::end_of_stream) { doClose(); return; }
    if (ec) { fail(ec, "read"); return; }
        handleRequest(doc_root_, std::move(req_), lambda_);
    }
    void onWrite(bool close, beast::error_code ec, std::size_t bytes_transferred) {
        boost::ignore_unused(bytes_transferred);
    if (ec) { fail(ec, "write"); return; }
    if (close) { doClose(); return; }
        res_ = nullptr; doRead();
    }
    void doClose() { beast::error_code ec; stream_.socket().shutdown(tcp::socket::shutdown_send, ec); }
};

class listener : public std::enable_shared_from_this<listener> {
        net::io_context& ioc_;
        tcp::acceptor acceptor_;
        std::string doc_root_;
    void init(tcp::endpoint endpoint) {
        acceptor_.open(endpoint.protocol());
        acceptor_.set_option(net::socket_base::reuse_address(true));
        acceptor_.bind(endpoint);
        acceptor_.listen();
    }
    public:
    listener(net::io_context& ioc, std::string const& doc_root)
        : ioc_(ioc), acceptor_(ioc), doc_root_(doc_root) {}

    static std::shared_ptr<listener> create(net::io_context& ioc, tcp::endpoint ep, const std::string& doc_root) {
        auto l = std::shared_ptr<listener>(new listener(ioc, doc_root));
        l->init(ep);
        return l;
    }
    void run() { doAccept(); }
    void doAccept() {
        acceptor_.async_accept(net::make_strand(ioc_), beast::bind_front_handler(&listener::onAccept, shared_from_this()));
    }
    void onAccept(beast::error_code ec, tcp::socket socket) {
        if (ec) fail(ec, "accept"); else std::make_shared<session>(std::move(socket), doc_root_)->run();
        doAccept();
    }
};

int main(int argc, char* argv[]) {
    try {
        unsigned short port = 8080;
        if (argc > 1) port = static_cast<unsigned short>(std::atoi(argv[1]));
        net::io_context ioc{1};
    listener::create(ioc, tcp::endpoint{net::ip::make_address("0.0.0.0"), port}, ".")->run();
        std::cout << "Pricing service listening on port " << port << std::endl;
        ioc.run();
    } catch (std::exception& e) {
        std::cerr << "Fatal error: " << e.what() << std::endl;
        return 1;
    }
    return 0;
}
