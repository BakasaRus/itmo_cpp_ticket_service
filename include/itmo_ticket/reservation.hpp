#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace itmo_ticket {

enum class ReservationStatus {
    Pending,
    Confirmed,
    Cancelled,
    Expired,
};

struct Reservation {
    std::string              id;
    std::string              event_id;
    std::vector<std::string> seat_ids;
    ReservationStatus        status{ReservationStatus::Pending};
    std::int64_t             created_at{};
    std::int64_t             expires_at{};
};

}  // namespace itmo_ticket
