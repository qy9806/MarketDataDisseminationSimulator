#pragma once

#include <optional>
#include <string>
#include <vector>

#include "orderbook.h"

namespace feeder {

enum class FeedAction { ADD, REMOVE, REPLACE, FILL };

// One replayed market-data event: an action + the order it acts on.
struct FeedEvent {
    FeedAction action;
    Order order;
    std::string match_id;
};

/*
Parse one CSV row "action,order_id,instrument,side,price,quantity[,match_id]" into an event.
FILL rows require a match ID and use quantity for the shares executed.
Returns nullopt on a blank line, the header row, or any malformed field.
 */
std::optional<FeedEvent> parse_feed_line(const std::string& line);

// Read a whole CSV feed file into an ordered list of events (bad/header rows skipped).
std::vector<FeedEvent> load_feed(const std::string& path);

}  // namespace feeder
