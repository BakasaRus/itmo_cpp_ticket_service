#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "itmo_ticket/event.hpp"
#include "itmo_ticket/ticket_service.hpp"

using itmo_ticket::Event;
using itmo_ticket::Seat;
using itmo_ticket::TicketService;

namespace {

Event makeEvent(std::string id, int rows = 3, int seats_per_row = 4) {
    Event event;
    event.id        = std::move(id);
    event.title     = "Test Concert";
    event.venue     = "Main Hall";
    event.starts_at = 1'700'000'000;
    for (int row = 1; row <= rows; ++row) {
        for (int number = 1; number <= seats_per_row; ++number) {
            Seat seat;
            seat.id     = "r" + std::to_string(row) + "-s" + std::to_string(number);
            seat.zone   = row == 1 ? "vip" : "regular";
            seat.price  = row == 1 ? 5000.0 : 1500.0 + row * 100.0;
            seat.row    = row;
            seat.number = number;
            event.seats.push_back(std::move(seat));
        }
    }
    return event;
}

}  // namespace

// -----------------------------------------------------------------------------
// Тесты, которые должны проходить на baseline.
// -----------------------------------------------------------------------------

TEST(TicketServiceTest, AddEventThenListSeats) {
    TicketService service;
    service.addEvent(makeEvent("e1"));

    const auto seats = service.availableSeats("e1", "", 10, 100);
    ASSERT_EQ(seats.size(), 10u);
    EXPECT_EQ(seats[0].seat_id, "r2-s1");
}

TEST(TicketServiceTest, ReserveMakesSeatUnavailable) {
    TicketService service;
    service.addEvent(makeEvent("e1"));

    const auto reservation = service.reserve("e1", {"r2-s1"}, 100, 60);
    EXPECT_FALSE(reservation.id.empty());

    const auto seats = service.availableSeats("e1", "", 100, 101);
    for (const auto& seat : seats) {
        EXPECT_NE(seat.seat_id, "r2-s1");
    }
}

TEST(TicketServiceTest, CancelReleasesSeat) {
    TicketService service;
    service.addEvent(makeEvent("e1"));

    const auto reservation = service.reserve("e1", {"r2-s1"}, 100, 60);
    ASSERT_TRUE(service.cancel(reservation.id));

    const auto seats = service.availableSeats("e1", "", 100, 101);
    bool found = false;
    for (const auto& seat : seats) {
        found = found || seat.seat_id == "r2-s1";
    }
    EXPECT_TRUE(found);
}

TEST(TicketServiceTest, ZoneFilterOnlyReturnsMatchingSeats) {
    TicketService service;
    service.addEvent(makeEvent("e1"));

    const auto seats = service.availableSeats("e1", "vip", 100, 100);
    ASSERT_EQ(seats.size(), 4u);
    for (const auto& seat : seats) {
        EXPECT_EQ(seat.zone, "vip");
    }
}

TEST(TicketServiceTest, ConfirmKeepsSeatUnavailable) {
    TicketService service;
    service.addEvent(makeEvent("e1"));

    const auto reservation = service.reserve("e1", {"r2-s1"}, 100, 60);
    ASSERT_TRUE(service.confirm(reservation.id, 110));

    const auto seats = service.availableSeats("e1", "", 100, 120);
    for (const auto& seat : seats) {
        EXPECT_NE(seat.seat_id, "r2-s1");
    }
}

TEST(TicketServiceTest, ReservationExpiresForAvailability) {
    TicketService service;
    service.addEvent(makeEvent("e1"));

    service.reserve("e1", {"r2-s1"}, 100, 10);

    const auto seats = service.availableSeats("e1", "", 100, 111);
    bool found = false;
    for (const auto& seat : seats) {
        found = found || seat.seat_id == "r2-s1";
    }
    EXPECT_TRUE(found);
}

TEST(TicketServiceTest, ConcurrentReserveAndListIsSafe) {
    TicketService service;
    service.addEvent(makeEvent("e1", 30, 20));

    std::vector<std::thread> threads;
    threads.reserve(8);

    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&, t]() {
            for (int i = 0; i < 200; ++i) {
                const std::string seat_id = "r" + std::to_string(2 + (i % 20)) +
                                            "-s" + std::to_string(1 + t);
                try {
                    service.reserve("e1", {seat_id}, 100 + i, 60);
                } catch (const std::exception&) {
                }
            }
        });
    }

    std::atomic<int> total_seen{0};
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&]() {
            for (int i = 0; i < 200; ++i) {
                const auto seats = service.availableSeats("e1", "regular", 20, 100 + i);
                total_seen.fetch_add(static_cast<int>(seats.size()),
                                     std::memory_order_relaxed);
            }
        });
    }

    for (auto& th : threads) {
        th.join();
    }
    EXPECT_GT(total_seen.load(), 0);
}

TEST(TicketServiceTest, ConcurrentReadMostlySmoke) {
    TicketService service;
    service.addEvent(makeEvent("e1", 20, 20));

    std::atomic<bool> stop{false};
    std::atomic<std::uint64_t> reads{0};
    std::atomic<std::uint64_t> writes{0};

    std::vector<std::thread> readers;
    readers.reserve(4);
    for (int t = 0; t < 4; ++t) {
        readers.emplace_back([&]() {
            while (!stop.load(std::memory_order_relaxed)) {
                const auto seats = service.availableSeats("e1", "regular", 30, 500);
                reads.fetch_add(1, std::memory_order_relaxed);
                (void)seats;
            }
        });
    }

    std::thread writer([&]() {
        int i = 0;
        while (!stop.load(std::memory_order_relaxed)) {
            const std::string seat_id = "r" + std::to_string(2 + (i % 40)) +
                                        "-s" + std::to_string(1 + (i % 20));
            try {
                service.reserve("e1", {seat_id}, 1000 + i, 30);
                writes.fetch_add(1, std::memory_order_relaxed);
            } catch (const std::exception&) {
            }
            ++i;
        }
    });

    std::this_thread::sleep_for(std::chrono::seconds(1));
    stop.store(true, std::memory_order_relaxed);
    for (auto& th : readers) th.join();
    writer.join();

    EXPECT_GT(reads.load(), 100u);
    EXPECT_GT(writes.load(), 0u);
}

// -----------------------------------------------------------------------------
// Помечены DISABLED_ — должны включиться и проходить после доработки сервиса.
// -----------------------------------------------------------------------------

TEST(TicketServiceTest, DISABLED_CannotReserveAlreadyPendingSeat) {
    TicketService service;
    service.addEvent(makeEvent("e1"));

    service.reserve("e1", {"r2-s1"}, 100, 60);
    EXPECT_THROW(service.reserve("e1", {"r2-s1"}, 101, 60), std::runtime_error);
}

TEST(TicketServiceTest, DISABLED_CannotReserveConfirmedSeat) {
    TicketService service;
    service.addEvent(makeEvent("e1"));

    const auto r = service.reserve("e1", {"r2-s1"}, 100, 60);
    ASSERT_TRUE(service.confirm(r.id, 110));
    EXPECT_THROW(service.reserve("e1", {"r2-s1"}, 120, 60), std::runtime_error);
}

TEST(TicketServiceTest, DISABLED_ExpiredReservationCannotBeConfirmed) {
    TicketService service;
    service.addEvent(makeEvent("e1"));

    const auto r = service.reserve("e1", {"r2-s1"}, 100, 10);
    EXPECT_FALSE(service.confirm(r.id, 111));
}

TEST(TicketServiceTest, DISABLED_ConfirmedReservationDoesNotExpire) {
    TicketService service;
    service.addEvent(makeEvent("e1"));

    const auto r = service.reserve("e1", {"r2-s1"}, 100, 10);
    ASSERT_TRUE(service.confirm(r.id, 105));

    const auto seats = service.availableSeats("e1", "", 100, 1000);
    for (const auto& seat : seats) {
        EXPECT_NE(seat.seat_id, "r2-s1");
    }
}

TEST(TicketServiceTest, DISABLED_DuplicateSeatsInOneReservationAreRejected) {
    TicketService service;
    service.addEvent(makeEvent("e1"));

    EXPECT_THROW(service.reserve("e1", {"r2-s1", "r2-s1"}, 100, 60),
                 std::runtime_error);
}
