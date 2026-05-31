#include "itmo_ticket/ticket_service.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace itmo_ticket {

namespace {

std::string makeReservationId(std::uint64_t n) {
    return "r-" + std::to_string(n);
}

}  // namespace

TicketService::TicketService()  = default;
TicketService::~TicketService() = default;

void TicketService::addEvent(Event event) {
    std::lock_guard<std::mutex> lk(mu_);
    if (events_.count(event.id) != 0) {
        return;
    }
    events_.emplace(event.id, std::move(event));
}

Reservation TicketService::reserve(std::string_view              event_id,
                                   const std::vector<std::string>& seat_ids,
                                   std::int64_t                  now,
                                   std::int64_t                  ttl_seconds) {
    std::lock_guard<std::mutex> lk(mu_);

    const auto event_it = events_.find(std::string(event_id));
    if (event_it == events_.end()) {
        throw std::runtime_error("event not found");
    }
    if (seat_ids.empty()) {
        throw std::runtime_error("seat_ids must not be empty");
    }
    for (const auto& seat_id : seat_ids) {
        if (!seatExistsLocked(event_id, seat_id)) {
            throw std::runtime_error("seat not found");
        }
        (void)seatIsBlockedLocked(event_id, seat_id, now);
    }

    Reservation reservation;
    reservation.id         = makeReservationId(next_reservation_id_++);
    reservation.event_id   = std::string(event_id);
    reservation.seat_ids   = seat_ids;
    reservation.status     = ReservationStatus::Pending;
    reservation.created_at = now;
    reservation.expires_at = now + ttl_seconds;

    reservations_.emplace(reservation.id, reservation);
    return reservation;
}

bool TicketService::confirm(std::string_view reservation_id, std::int64_t /*now*/) {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = reservations_.find(std::string(reservation_id));
    if (it == reservations_.end()) {
        return false;
    }
    if (cancelled_.count(it->second.id) != 0) {
        return false;
    }
    it->second.status = ReservationStatus::Confirmed;
    return true;
}

bool TicketService::cancel(std::string_view reservation_id) {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = reservations_.find(std::string(reservation_id));
    if (it == reservations_.end()) {
        return false;
    }
    cancelled_.insert(it->second.id);
    it->second.status = ReservationStatus::Cancelled;
    return true;
}

std::vector<SeatOffer> TicketService::availableSeats(std::string_view event_id,
                                                     std::string_view zone,
                                                     std::size_t      limit,
                                                     std::int64_t     now) const {
    std::lock_guard<std::mutex> lk(mu_);

    const auto event_it = events_.find(std::string(event_id));
    if (event_it == events_.end()) {
        return {};
    }

    std::vector<SeatOffer> offers;
    offers.reserve(event_it->second.seats.size());
    for (const auto& seat : event_it->second.seats) {
        if (!zone.empty() && seat.zone != zone) {
            continue;
        }
        if (seatIsBlockedLocked(event_id, seat.id, now)) {
            continue;
        }
        offers.push_back({seat.id, seat.zone, seat.price, seat.row, seat.number});
    }

    std::sort(offers.begin(), offers.end(), [](const SeatOffer& a, const SeatOffer& b) {
        if (a.price != b.price) return a.price < b.price;
        if (a.row != b.row) return a.row < b.row;
        if (a.number != b.number) return a.number < b.number;
        return a.seat_id < b.seat_id;
    });

    if (offers.size() > limit) {
        offers.resize(limit);
    }
    return offers;
}

bool TicketService::seatExistsLocked(std::string_view event_id,
                                     std::string_view seat_id) const {
    const auto event_it = events_.find(std::string(event_id));
    if (event_it == events_.end()) {
        return false;
    }
    for (const auto& seat : event_it->second.seats) {
        if (seat.id == seat_id) {
            return true;
        }
    }
    return false;
}

bool TicketService::seatIsBlockedLocked(std::string_view event_id,
                                        std::string_view seat_id,
                                        std::int64_t     now) const {
    for (const auto& [_, reservation] : reservations_) {
        if (cancelled_.count(reservation.id) != 0) {
            continue;
        }
        if (reservation.event_id != event_id) {
            continue;
        }
        if (reservation.status == ReservationStatus::Expired) {
            continue;
        }
        if (reservation.expires_at < now) {
            continue;
        }
        if (std::find(reservation.seat_ids.begin(),
                      reservation.seat_ids.end(),
                      seat_id) != reservation.seat_ids.end()) {
            return true;
        }
    }
    return false;
}

}  // namespace itmo_ticket
