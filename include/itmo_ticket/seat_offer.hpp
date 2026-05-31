#pragma once

#include <string>

namespace itmo_ticket {

struct SeatOffer {
    std::string seat_id;
    std::string zone;
    double      price{};
    int         row{};
    int         number{};
};

}  // namespace itmo_ticket
