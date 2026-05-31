#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "itmo_ticket/event.hpp"
#include "itmo_ticket/reservation.hpp"
#include "itmo_ticket/seat_offer.hpp"

namespace itmo_ticket {

// In-memory сервис бронирования. API менять нельзя: он соответствует HTTP-ручкам.
class TicketService {
public:
    TicketService();
    ~TicketService();

    TicketService(const TicketService&)            = delete;
    TicketService& operator=(const TicketService&) = delete;

    // POST /v1/events
    void addEvent(Event event);

    // POST /v1/events/{id}/reservations
    Reservation reserve(std::string_view              event_id,
                        const std::vector<std::string>& seat_ids,
                        std::int64_t                  now,
                        std::int64_t                  ttl_seconds);

    // POST /v1/reservations/{id}/confirm
    bool confirm(std::string_view reservation_id, std::int64_t now);

    // DELETE /v1/reservations/{id}
    bool cancel(std::string_view reservation_id);

    // GET /v1/events/{id}/seats?zone=...&limit=...
    std::vector<SeatOffer> availableSeats(std::string_view event_id,
                                          std::string_view zone,
                                          std::size_t      limit,
                                          std::int64_t     now) const;

private:
    bool seatExistsLocked(std::string_view event_id, std::string_view seat_id) const;
    bool seatIsBlockedLocked(std::string_view event_id,
                             std::string_view seat_id,
                             std::int64_t     now) const;

    std::unordered_map<std::string, Event>       events_;
    std::unordered_map<std::string, Reservation> reservations_;
    std::unordered_set<std::string>              cancelled_;

    mutable std::mutex mu_;
    std::uint64_t      next_reservation_id_{1};
};

}  // namespace itmo_ticket
