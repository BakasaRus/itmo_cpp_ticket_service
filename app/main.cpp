#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include <httplib.h>
#include <nlohmann/json.hpp>

#include "itmo_ticket/event.hpp"
#include "itmo_ticket/reservation.hpp"
#include "itmo_ticket/ticket_service.hpp"

namespace {

constexpr const char* kDefaultHost = "0.0.0.0";
constexpr int         kDefaultPort = 8080;

using json = nlohmann::json;

std::int64_t unixNow() {
    using namespace std::chrono;
    return duration_cast<seconds>(system_clock::now().time_since_epoch()).count();
}

itmo_ticket::Seat parseSeat(const json& j) {
    itmo_ticket::Seat seat;
    seat.id     = j.value("id", std::string{});
    seat.zone   = j.value("zone", std::string{});
    seat.price  = j.value("price", 0.0);
    seat.row    = j.value("row", 0);
    seat.number = j.value("number", 0);
    return seat;
}

itmo_ticket::Event parseEvent(const json& j) {
    itmo_ticket::Event event;
    event.id        = j.value("id", std::string{});
    event.title     = j.value("title", std::string{});
    event.venue     = j.value("venue", std::string{});
    event.starts_at = j.value("starts_at", std::int64_t{0});
    for (const auto& item : j.value("seats", json::array())) {
        event.seats.push_back(parseSeat(item));
    }
    return event;
}

std::string statusToString(itmo_ticket::ReservationStatus status) {
    switch (status) {
        case itmo_ticket::ReservationStatus::Pending:
            return "pending";
        case itmo_ticket::ReservationStatus::Confirmed:
            return "confirmed";
        case itmo_ticket::ReservationStatus::Cancelled:
            return "cancelled";
        case itmo_ticket::ReservationStatus::Expired:
            return "expired";
    }
    return "unknown";
}

json reservationToJson(const itmo_ticket::Reservation& r) {
    return {
        {"id", r.id},
        {"event_id", r.event_id},
        {"seat_ids", r.seat_ids},
        {"status", statusToString(r.status)},
        {"created_at", r.created_at},
        {"expires_at", r.expires_at},
    };
}

void writeJson(httplib::Response& res, int status, const json& body) {
    res.status = status;
    res.set_content(body.dump(), "application/json");
}

}  // namespace

int main(int /*argc*/, char** /*argv*/) {
    itmo_ticket::TicketService service;
    httplib::Server            server;

    server.Get("/health", [](const httplib::Request& /*req*/, httplib::Response& res) {
        writeJson(res, 200, {{"ok", true}});
    });

    server.Post("/v1/events", [&](const httplib::Request& req, httplib::Response& res) {
        try {
            auto event = parseEvent(json::parse(req.body));
            if (event.id.empty() || event.seats.empty()) {
                writeJson(res, 400, {{"error", "id and seats are required"}});
                return;
            }
            service.addEvent(std::move(event));
            writeJson(res, 201, {{"ok", true}});
        } catch (const std::exception& e) {
            writeJson(res, 400, {{"error", "bad json"}, {"detail", e.what()}});
        }
    });

    server.Post(R"(/v1/events/([^/]+)/reservations)", [&](const httplib::Request& req,
                                                           httplib::Response& res) {
        try {
            const std::string event_id = req.matches[1].str();
            const auto j = json::parse(req.body);
            const auto seat_ids = j.at("seat_ids").get<std::vector<std::string>>();
            const auto ttl = j.value("ttl_seconds", std::int64_t{15 * 60});
            const auto now = j.value("now", unixNow());
            const auto reservation = service.reserve(event_id, seat_ids, now, ttl);
            writeJson(res, 201, reservationToJson(reservation));
        } catch (const std::exception& e) {
            writeJson(res, 409, {{"error", "cannot reserve"}, {"detail", e.what()}});
        }
    });

    server.Post(R"(/v1/reservations/([^/]+)/confirm)", [&](const httplib::Request& req,
                                                            httplib::Response& res) {
        const std::string id = req.matches[1].str();
        if (!service.confirm(id, unixNow())) {
            writeJson(res, 404, {{"error", "reservation not found"}});
            return;
        }
        writeJson(res, 200, {{"ok", true}});
    });

    server.Delete(R"(/v1/reservations/([^/]+))", [&](const httplib::Request& req,
                                                      httplib::Response& res) {
        const std::string id = req.matches[1].str();
        if (!service.cancel(id)) {
            writeJson(res, 404, {{"error", "reservation not found"}});
            return;
        }
        res.status = 204;
    });

    server.Get(R"(/v1/events/([^/]+)/seats)", [&](const httplib::Request& req,
                                                   httplib::Response& res) {
        const std::string event_id = req.matches[1].str();
        const std::string zone = req.get_param_value("zone");
        std::size_t limit = 20;
        try {
            if (req.has_param("limit")) {
                limit = static_cast<std::size_t>(std::stoul(req.get_param_value("limit")));
            }
        } catch (const std::exception&) {
            writeJson(res, 400, {{"error", "limit must be integer"}});
            return;
        }

        const auto offers = service.availableSeats(event_id, zone, limit, unixNow());
        json body = json::array();
        for (const auto& offer : offers) {
            body.push_back({
                {"seat_id", offer.seat_id},
                {"zone", offer.zone},
                {"price", offer.price},
                {"row", offer.row},
                {"number", offer.number},
            });
        }
        writeJson(res, 200, body);
    });

    std::cout << "ticket_service listening on " << kDefaultHost << ":" << kDefaultPort << "\n";
    if (!server.listen(kDefaultHost, kDefaultPort)) {
        std::cerr << "failed to bind " << kDefaultHost << ":" << kDefaultPort << "\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
