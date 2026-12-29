// Copyright 2026 Fredrik Dahlberg
// SPDX-License-Identifier: Apache-2.0

#include <iostream>

#include "org/limitless/orderbook/OrderBook.hpp"

using namespace org::limitless::orderbook;

int main()
{
    OrderStore store(1'000'000); // room for the live orders of all books that share it
    OrderBook<> ericsson(store);

    // Prices are integers in whatever unit the feed has, here 1/10,000.
    const bool isRight = ericsson.add(17, Side::BID, 99'4000, 500) == Result::OK && // a new order
                         ericsson.add(18, Side::ASK, 99'5000, 300) == Result::OK &&
                         ericsson.reduce(17, 200) == Result::OK; // partly executed or cancelled
    if (!isRight)
    {
        std::cerr << "messages were lost, or there is no room\n";
        return 1;
    }

    if (ericsson.endOfEvent() == 0) // the best level of a side may have changed
    {
        const Level* bid = ericsson.best(Side::BID); // nullptr if there is none
        const Level* ask = ericsson.best(Side::ASK);
        if (bid != nullptr && ask != nullptr)
        {
            std::cout << bid->quantity << " at " << bid->price << ", " << ask->quantity << " at " << ask->price << "\n";
        }
    }
}
