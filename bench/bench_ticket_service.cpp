#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include <benchmark/benchmark.h>
#include <nlohmann/json.hpp>

#include "itmo_ticket/event.hpp"
#include "itmo_ticket/ticket_service.hpp"

namespace {

using json = nlohmann::json;

const char* dataPath() {
    if (const char* p = std::getenv("ITMO_TICKET_DATA")) return p;
    return ITMO_TICKET_DEFAULT_DATA;
}

const char* metaPath() {
    if (const char* p = std::getenv("ITMO_TICKET_META")) return p;
    return ITMO_TICKET_DEFAULT_META;
}

struct Dataset {
    std::vector<itmo_ticket::Event> events;
    std::vector<std::string>        hot_events;
    std::vector<std::string>        zones;
};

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
    for (const auto& item : j.at("seats")) {
        event.seats.push_back(parseSeat(item));
    }
    return event;
}

const Dataset& dataset() {
    static const Dataset ds = []() {
        Dataset d;
        std::ifstream in(dataPath());
        if (!in) {
            std::cerr << "FATAL: cannot open dataset " << dataPath()
                      << " — run scripts/gen_dataset.py first\n";
            std::exit(1);
        }
        std::string line;
        while (std::getline(in, line)) {
            if (line.empty()) continue;
            d.events.push_back(parseEvent(json::parse(line)));
        }

        std::ifstream min(metaPath());
        if (!min) {
            std::cerr << "FATAL: cannot open meta " << metaPath() << "\n";
            std::exit(1);
        }
        const auto meta = json::parse(min);
        d.hot_events = meta.at("hot_events").get<std::vector<std::string>>();
        d.zones      = meta.at("zones").get<std::vector<std::string>>();
        return d;
    }();
    return ds;
}

const itmo_ticket::TicketService& warmService() {
    static const itmo_ticket::TicketService& service = []() -> const itmo_ticket::TicketService& {
        static itmo_ticket::TicketService s;
        for (const auto& event : dataset().events) {
            s.addEvent(event);
        }
        return s;
    }();
    return service;
}

std::unique_ptr<itmo_ticket::TicketService> warmMutableService() {
    auto service = std::make_unique<itmo_ticket::TicketService>();
    for (const auto& event : dataset().events) {
        service->addEvent(event);
    }
    return service;
}

}  // namespace

static void BM_AvailableSeats_HotEvent(benchmark::State& state) {
    const auto& service = warmService();
    const auto& d = dataset();
    std::mt19937 rng(0xC0FFEE);
    std::uniform_int_distribution<std::size_t> pick(0, d.hot_events.size() - 1);
    for (auto _ : state) {
        const auto& event_id = d.hot_events[pick(rng)];
        auto seats = service.availableSeats(event_id, "", 20, 1'700'000'100);
        benchmark::DoNotOptimize(seats);
    }
}
BENCHMARK(BM_AvailableSeats_HotEvent)->Unit(benchmark::kMicrosecond);

static void BM_AvailableSeats_WithZoneFilter(benchmark::State& state) {
    const auto& service = warmService();
    const auto& d = dataset();
    std::mt19937 rng(0xBEEF);
    std::uniform_int_distribution<std::size_t> pickEvent(0, d.hot_events.size() - 1);
    std::uniform_int_distribution<std::size_t> pickZone(0, d.zones.size() - 1);
    for (auto _ : state) {
        const auto& event_id = d.hot_events[pickEvent(rng)];
        const auto& zone = d.zones[pickZone(rng)];
        auto seats = service.availableSeats(event_id, zone, 20, 1'700'000'100);
        benchmark::DoNotOptimize(seats);
    }
}
BENCHMARK(BM_AvailableSeats_WithZoneFilter)->Unit(benchmark::kMicrosecond);

static void BM_Reserve_HotEvent(benchmark::State& state) {
    auto service = warmMutableService();
    const auto& event_id = dataset().hot_events.front();
    std::size_t i = 0;
    for (auto _ : state) {
        const std::string seat_id = "r" + std::to_string(1 + (i % 120)) +
                                    "-s" + std::to_string(1 + (i % 80));
        auto r = service->reserve(event_id, {seat_id}, 1'700'000'000 + static_cast<std::int64_t>(i), 900);
        benchmark::DoNotOptimize(r);
        ++i;
    }
    state.SetItemsProcessed(static_cast<int64_t>(state.iterations()));
}
BENCHMARK(BM_Reserve_HotEvent)->Unit(benchmark::kMicrosecond);

static void BM_CancelledReservationsDoNotPoisonAvailability(benchmark::State& state) {
    auto service = warmMutableService();
    const auto& event_id = dataset().hot_events.front();
    std::vector<std::string> reservations;
    reservations.reserve(20'000);
    for (int i = 0; i < 20'000; ++i) {
        const std::string seat_id = "r" + std::to_string(1 + (i % 120)) +
                                    "-s" + std::to_string(1 + (i % 80));
        auto r = service->reserve(event_id, {seat_id}, 1'700'000'000 + i, 900);
        reservations.push_back(r.id);
    }
    for (const auto& id : reservations) {
        service->cancel(id);
    }

    for (auto _ : state) {
        auto seats = service->availableSeats(event_id, "", 20, 1'700'100'000);
        benchmark::DoNotOptimize(seats);
    }
}
BENCHMARK(BM_CancelledReservationsDoNotPoisonAvailability)->Unit(benchmark::kMicrosecond);
