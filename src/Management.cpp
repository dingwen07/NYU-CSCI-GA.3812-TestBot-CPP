#include "Management.h"

#include <uuid/uuid.h>
// #include <influxdb-cxx/InfluxDBFactory.h>

#include <cpr/cpr.h> // Make sure to include the cpr header

#include <InfluxDBFactory.h>

#include <optional>

#include "INIReader.h"

std::string Management::generate_uuid(std::string bot_id) {
  std::cout << bot_id << std::endl;
  uuid_t uuid;
  char uuid_str[37];
  memset(uuid_str, 0, sizeof(uuid_str));
  uuid_str[36] = '\0';
  uuid_generate(uuid);
  uuid_unparse(uuid, uuid_str);
  if (bot_id.empty()) {
    return std::string(uuid_str);
  } else {
    return bot_id + "--" + std::string(uuid_str);
  }
}

MarketDict Management::init_market_dict() {
  MarketDict market_dict;
  for (const auto &security : market_event_securities_) {
    LevelMap level_map;
    for (const auto &level : market_event_queue_) {
      level_map[level] = std::unordered_map<std::string, double>();
    }
    market_dict[security] = level_map;
  }
  return market_dict;
}

TrendDict Management::init_trend_dict() {
  TrendDict trend_dict;
  for (const auto &security : market_event_securities_) {
    std::unordered_map<std::string, int> level_map;
    for (const auto &level : market_event_queue_) {
      level_map[level] = 0;
    }
    trend_dict[security] = level_map;
  }
  return trend_dict;
}

PriceMap Management::init_sec_prices() {
  // PriceMap sec_prices;
  // for (const auto& security : market_event_securities_) {
  //   sec_prices[security] = std::nullopt;  // Initialize with no price
  // }
  // return sec_prices;
  return PriceMap();
}

InventoryMap Management::init_inventory() {
  InventoryMap inventory;
  for (const auto &security : securities_) {
    inventory[security] = 0.0; // Initialize inventory for each security
  }
  return inventory;
}

void Management::save_order_being_sent(
    std::map<std::string, std::string> order) {
  int order_id = std::stoi(order.at("orderNo"));

  inIds_to_orders_sent_[order_id] = order;
}

int Management::get_sec_idx(const std::string &symb) {
  auto it = std::find(securities_.begin(), securities_.end(), symb);
  if (it != securities_.end()) {
    return std::distance(securities_.begin(), it);
  }
  return -1; // Not found
}

bool Management::check_condition(const std::string &symb) {
  int sec_idx = get_sec_idx(symb);
  for (const LimitSettings &setting : limits_) {
    if (setting.shut_down) {
      conn_l1_.reset();
      conn_l2_.reset();
      conn_trade_.reset();
      conn_ack_.reset();
      conn_clearing_.reset();
      conn2_.reset();
      std::exit(0);
    }
  }
  if (net_worth_ < 0.0) {
    std::cout << "Bot has low net worth" << std::endl;
  }
  const auto &limit = limits_[sec_idx];

  double now_seconds = std::chrono::duration_cast<std::chrono::seconds>(
                           std::chrono::system_clock::now().time_since_epoch())
                           .count();

  if (now_seconds - previous_order_time_ >= limit.time_delay) {
    double outstanding_qty = 0.0;
    int outstanding_count = 0;
    for (const auto &pair : inIds_to_orders_confirmed_) {
      try {
        if (pair.second.at("symb") == symb) {
          outstanding_qty += std::stod(pair.second.at("remainingQty"));
          outstanding_count++;
        }
      } catch (const std::bad_variant_access &e) {
        std::cerr << "Type mismatch error: " << e.what() << std::endl;
      } catch (const std::out_of_range &e) {
        std::cerr << "Missing key in map: " << e.what() << std::endl;
      }
    }

    if (outstanding_qty <= limit.orders_outstanding_limit &&
        outstanding_count <= limit.orders_send_limit) {
      return true;
    }
  }
  return false;
}

bool Management::management_send_order(
    std::map<std::string, std::string> order) {
  if (std::stoi(order.at("origQty")) <= 0 ||
      std::stod(order.at("price")) <= 0.0) {
    std::cerr << "Order quantity and price must be greater than zero."
              << std::endl;
    return false;
  }
  if (check_condition(order.at("symb"))) {
    save_order_being_sent(order);
    send_order(order);
    previous_order_time_ =
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count();
    return true;
  }
  return false;
}

void Management::update_inventory(const std::string &symb, double size) {
  if (inventory_.find(symb) != inventory_.end()) {
    inventory_[symb] += size;
  } else {
    std::cerr << "Security " << symb << " not found in inventory." << std::endl;
  }
}

void Management::update_cash(const int size, const double price) {
  cash_balance_ += size * price;
}

void Management::update_order_remain(const int ex_id, const int size,
                                     const std::string &symb) {
  int sec_idx = get_sec_idx(symb);
  int in_id = exIds_to_inIds_[sec_idx][ex_id];
  inIds_to_orders_confirmed_[in_id]["remainingQty"] = std::to_string(
      std::stoi(inIds_to_orders_confirmed_[in_id]["remainingQty"]) - size);
  if (std::stoi(inIds_to_orders_confirmed_[in_id]["remainingQty"]) <= 0) {
    inIds_to_orders_confirmed_.erase(in_id);
  }
}

void Management::update_inventory_value() {
  double new_inventory_value = 0.0;
  for (const auto &sec : securities_) {
    if (mid_market_.find(sec) != mid_market_.end()) {
      new_inventory_value +=
          inventory_[sec] * mid_market_[sec] * value_point_[sec.substr(0, 2)];
    } else {
      std::cerr << "Mid market price for " << sec << " is not available."
                << std::endl;
    }
  }
}

void Management::update_networth() {
  net_worth_ = cash_balance_ + inventory_value_;
}

void Management::update_with_trade(const TradeOrder &trade_obj, int side,
                                   int ex_id) {
  if (std::find(securities_.begin(), securities_.end(), trade_obj.symbol()) !=
      securities_.end()) {
    update_inventory(trade_obj.symbol(), side * trade_obj.tradesize());
    update_cash(trade_obj.tradesize(),
                margin_ * value_point_[trade_obj.symbol().substr(0, 2)] *
                    trade_obj.tradeprice() * (-side));
    update_order_remain(ex_id, trade_obj.tradesize(), trade_obj.symbol());
    update_inventory_value();
    update_networth();
  }
}

std::pair<int, int>
Management::condition_to_accept_trade(const TradeOrder &trade_obj) {
  
  try {
  int ex_id = 0;
  int sec_idx = get_sec_idx(trade_obj.symbol());
  if (exIds_to_inIds_[sec_idx].count(trade_obj.buyorderno())) {
    return {trade_obj.buyorderno(), 1};
  } else if (exIds_to_inIds_[sec_idx].count(trade_obj.sellorderno())) {
    return {trade_obj.sellorderno(), -1};
  } else {
    return {ex_id, 0};
  }
  } catch (const std::exception &e) {
    std::cerr << "Error in condition_to_accept_trade: " << e.what() << std::endl;
    return {0, 0};
  }
}

void Management::callback_for_trades(const TradeOrder &trade_obj) {
  double volume = traded_volume_[trade_obj.symbol()] + trade_obj.tradesize();
  vwap_[trade_obj.symbol()] =
      (vwap_[trade_obj.symbol()] * traded_volume_[trade_obj.symbol()] +
       trade_obj.tradeprice() * trade_obj.tradesize()) /
      volume;
  traded_volume_[trade_obj.symbol()] = volume;
  int ex_id, side;
  std::tie(ex_id, side) = condition_to_accept_trade(trade_obj);
  if (side == -1 || side == 1) {
    update_with_trade(trade_obj, side, ex_id);
  } else {
    std::cerr << "Trade order not found in inIds_to_exIds_." << std::endl;
  }
}

void Management::update_with_ack(const aM &ack_obj) {
  int in_id = ack_obj.internalorderno();
  int ex_id = ack_obj.orderno();

  int sec_idx = get_sec_idx(ack_obj.symb());

  if (ack_obj.action() == "A" && inIds_to_orders_sent_.count(in_id)) {
    auto id = inIds_to_orders_sent_.find(in_id);
    if (id != inIds_to_orders_sent_.end()) {
      inIds_to_orders_confirmed_.insert(*id);
      inIds_to_orders_sent_.erase(id);
      exIds_to_inIds_[sec_idx][ex_id] = in_id;
      inIds_to_exIds_[in_id] = ex_id;
    } else {
      std::cerr << "Order with internal ID " << in_id
                << " not found in inIds_to_orders_sent_." << std::endl;
    }
  } else if (ack_obj.action() == "D" && inIds_to_orders_confirmed_.count(
                                            exIds_to_inIds_[sec_idx][ex_id])) {
    in_id = exIds_to_inIds_[sec_idx][ex_id];
    auto id = inIds_to_orders_confirmed_.find(in_id);
    if (id != inIds_to_orders_confirmed_.end()) {
      inIds_to_orders_sent_.insert(*id);
      inIds_to_orders_confirmed_.erase(id);
    } else {
      std::cerr << "Order with internal ID " << in_id
                << " not found in inIds_to_orders_confirmed_." << std::endl;
    }
  } else if (ack_obj.action() == "M" && inIds_to_orders_confirmed_.count(
                                            exIds_to_inIds_[sec_idx][in_id])) {
    in_id = exIds_to_inIds_[sec_idx][in_id];
    exIds_to_inIds_[sec_idx][ex_id] = in_id;
    inIds_to_exIds_[in_id] = ex_id;
  }
}

void Management::callback_for_acks(const aM &ack_obj) {
  if (std::find(securities_.begin(), securities_.end(), ack_obj.symb()) !=
          securities_.end() &&
      ack_obj.strategy() == strategy_) {
    update_with_ack(ack_obj);
  }
}

void Management::update_trend(TrendDict &trend_dict, std::string symbol,
                              std::string level, double old_price,
                              double new_price) {
  if (new_price > old_price) {
    trend_dict[symbol][level] = 1;
  } else if (new_price < old_price) {
    trend_dict[symbol][level] = -1;
  } else {
    trend_dict[symbol][level] = 0;
  }
}

void Management::update_market_dict(
    std::unordered_map<std::string, std::variant<float, std::string>> tob) {
  std::string symbol = std::get<std::string>(tob["symb"]);
  for (auto &level : market_event_queue_) {
    if (tob.count(level + "AskPrice") && tob.count(level + "BidPrice")) {
      if (market_dict_[symbol][level].size() > 0) {
        update_trend(bid_trend_, symbol, level,
                     market_dict_[symbol][level]["BidPrice"],
                     std::get<float>(tob[level + "BidPrice"]));
        update_trend(ask_trend_, symbol, level,
                     market_dict_[symbol][level]["AskPrice"],
                     std::get<float>(tob[level + "AskPrice"]));
      }
      market_dict_[symbol][level]["AskPrice"] =
          std::get<float>(tob[level + "AskPrice"]);
      market_dict_[symbol][level]["BidPrice"] =
          std::get<float>(tob[level + "BidPrice"]);
      market_dict_[symbol][level]["AskSize"] =
          std::get<float>(tob[level + "AskSize"]);
      market_dict_[symbol][level]["BidSize"] =
          std::get<float>(tob[level + "BidSize"]);
    }
  }
  mid_market_[symbol] = 0.5 * (market_dict_[symbol]["L1"]["AskPrice"] +
                               market_dict_[symbol]["L1"]["BidPrice"]);
}

void Management::update_latest_level_data(
    std::unordered_map<std::string, std::variant<float, std::string>> tob) {
  std::string symbol = std::get<std::string>(tob["symb"]);
  latest_level_data_[symbol] = tob;
}

void Management::callback_for_levels(
    std::unordered_map<std::string, std::variant<float, std::string>> tob) {
  update_market_dict(tob);
  update_latest_level_data(tob);
  if (std::find(securities_.begin(), securities_.end(),
                std::get<std::string>(tob["symb"])) != securities_.end()) {
    update_inventory_value();
    update_networth();
  }
}

void Management::callback_for_clearing(const Clearing &clearning_obj) {
  int sec_idx = get_sec_idx(clearning_obj.symb());
  if (std::find(securities_.begin(), securities_.end(), clearning_obj.symb()) !=
          securities_.end() &&
      sec_idx != -1) {
    limits_[sec_idx].inventory_limit = clearning_obj.inventorylimit();
    limits_[sec_idx].time_delay = clearning_obj.timedelay();
    limits_[sec_idx].orders_outstanding_limit =
        clearning_obj.ordersoutstandinglimit();
    limits_[sec_idx].orders_send_limit = clearning_obj.orderssendlimit();
    limits_[sec_idx].shut_down = clearning_obj.shutdown();
  } else {
    std::cerr << "Order limits updated by Clearing Agent for symbol: "
              << clearning_obj.symb() << " failed!" << std::endl;
  }
}

std::pair<double, int> Management::final_order(int qty, std::string action,
                                               int exec_t) {
  std::string sym = securities_[0];
  std::string book_side;
  std::string side;
  if (action == "buy") {
    book_side = "Ask";
    side = "B";
  } else {
    book_side = "Bid";
    side = "S";
  }
  double benchmark_price = mid_market_[sym];
  double benchmark_vwap = vwap_[sym];

  int qty_target = qty;

  auto t_start = std::chrono::steady_clock::now();

  double pv = 0.0;

  while (qty > 0 and std::chrono::steady_clock::now() - t_start <
                         std::chrono::seconds(exec_t)) {
    std::vector<std::string> book_levels = market_event_queue_;
    int size = 0;
    std::vector<double> order_prices;
    std::vector<int> order_qty;
    while (size < qty && book_levels.size() > 0) {
      std::string level = book_levels.front();
      book_levels.erase(book_levels.begin());
      if (market_dict_.count(sym) && market_dict_[sym].count(level) &&
          market_dict_[sym][level].count(book_side + "Size") &&
          market_dict_[sym][level].count(book_side + "Price")) {
        int size_level = std::min(static_cast<double>(qty - size),
                                  market_dict_[sym][level][book_side + "Size"]);
        size += size_level;
        order_prices.push_back(market_dict_[sym][level][book_side + "Price"]);
        order_qty.push_back(size_level);
      }
    }
    std::vector<std::map<std::string, std::string>> orders;
    for (size_t i = 0; i < order_prices.size(); ++i) {
      std::map<std::string, std::string> order = {
          {"symb", sym},
          {"price", std::to_string(order_prices[i])},
          {"origQty", std::to_string(order_qty[i])},
          {"status", "A"},
          {"remainingQty", std::to_string(order_qty[i])},
          {"action", "A"},
          {"side", side},
          {"FOK", std::to_string(0)},
          {"AON", std::to_string(0)},
          {"strategy", strategy_},
          {"orderNo", std::to_string(internal_id_)}};
      management_send_order(order);
      orders.push_back(order);
      internal_id_ += 1;
    }
    qty = 0;
    for (auto order : orders) {
      int in_id = std::stoi(order["orderNo"]);
      if (inIds_to_orders_confirmed_.count(in_id)) {
        order = inIds_to_orders_confirmed_[in_id];
        order["orderNo"] = inIds_to_exIds_[in_id];
        cancel_order(order);
        qty += std::stoi(order["remainingQty"]);
        pv += std::stod(order["price"]) *
              (std::stoi(order["origQty"]) - std::stoi(order["remainingQty"]));
      } else {
        pv += std::stod(order["price"]) * std::stoi(order["origQty"]);
      }
    }
  }

  return {pv, qty};
}

std::pair<double, double>
Management::final_liquidation(double qty, std::string action, int exec_t) {
  double penalty = 0.0;
  double pv_final = 0.0;
  int qty_final = 0;
  if (qty > 0) {
    std::tie(pv_final, qty_final) = final_order(qty, action, exec_t);
    penalty = penalty_ * qty;
  }
  return {penalty, pv_final};
}

void Management::save_record(std::string exec_algo, std::string sym,
                             std::string action, int qty, int slices,
                             double time_t, int qty_exec, double tc,
                             double penalty, double bp, double vwap) {
  // std::string complete_url =
  //     "http://" + db_config_.token + "@" + db_config_.influxdb_host + ":" +
  //     std::to_string(db_config_.port) + "?db=" + db_config_.bucket;
  // std::cout << "influxdb complete url: " << complete_url << std::endl;
  // try{
  //   // auto influxdb = influxdb::InfluxDBFactory::Get(complete_url);
  //   auto influxdb = influxdb::InfluxDBFactory::GetV2()
  //   influxdb->write(influxdb::Point{"botresults"}
  //                       .addTag("AgentID", bot_id_)
  //                       .addTag("ExecAlgo", exec_algo)
  //                       .addField("Symb", sym)
  //                       .addField("Action", action)
  //                       .addField("ExecTargetQty", qty)
  //                       .addField("ExecSlices", slices)
  //                       .addField("ExecTime(secs)", time_t)
  //                       .addField("ExecActualQty", qty_exec)
  //                       .addField("TransactionCost", tc)
  //                       .addField("Penalty", penalty)
  //                       .addField("BenchmarkPrice", bp)
  //                       .addField("BenchmarkVWAP", vwap)
  //                       .setTimestamp(std::chrono::system_clock::now()));
  //   std::cout << "Successfully wrote record to InfluxDB." << std::endl;
  //   } catch (const std::exception & e){
  //     std::cerr << "Error writing influxdb " << e.what() << std::endl;
  //   }

  std::string url = "http://" + db_config_.influxdb_host + ":" +
                    std::to_string(db_config_.port) + "/api/v2/write";

  cpr::Parameters params = {{"org", db_config_.org},
                            {"bucket", db_config_.bucket},
                            {"precision", "ns"}};

  cpr::Header headers = {{"Authorization", "Token " + db_config_.token},
                         {"Content-Type", "text/plain; charset=utf-8"},
                         {"Accept", "application/json"}};

  auto now = std::chrono::system_clock::now();
  auto timestamp_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                          now.time_since_epoch())
                          .count();

  std::stringstream lp_body;
  lp_body << "botresults" << ",AgentID=" << bot_id_ // Tag
          << ",ExecAlgo=" << exec_algo              // Tag
          << " "                      // Space separating tags from fields
          << "Symb=\"" << sym << "\"" // String fields must be in quotes
          << ",Action=\"" << action << "\"" << ",ExecTargetQty=" << qty
          << "i" // Integer fields should end with 'i'
          << ",ExecSlices=" << slices << "i"
          << ",ExecTime(secs)=" << int(time_t) << "i"
          << ",ExecActualQty=" << qty_exec << "i" << ",TransactionCost=" << tc
          << ",Penalty=" << penalty << ",BenchmarkPrice=" << bp
          << ",BenchmarkVWAP=" << vwap
          << " " // Space separating fields from timestamp
          << timestamp_ns;

  cpr::Response r =
      cpr::Post(cpr::Url{url}, params, headers, cpr::Body{lp_body.str()});

  if (r.status_code >= 400) {
    std::cerr << "Error writing to InfluxDB via API. Status code: "
              << r.status_code << std::endl;
    std::cerr << "Response: " << r.text
              << std::endl; // InfluxDB provides detailed error messages here
  } else {
    std::cout << "Successfully wrote record to InfluxDB via API." << std::endl;
  }
}

void Management::stop(std::unordered_map<std::string, std::string> stat,
                      bool log) {
  terminate_ = true;
  std::string exec_algo = stat["strategy"];
  std::string sym = stat["sym"];
  std::string action = stat["action"];
  double pv = std::stod(stat["pv"]);
  int qty_target = std::stoi(stat["qty_target"]);
  int qty = std::stoi(stat["qty"]);
  double benchmark_price = std::stod(stat["bp"]);
  double benchmark_vwap = std::stod(stat["vwap"]);
  double time_t = std::stod(stat["time_t"]);
  int slices = std::stoi(stat["slices"]);

  double cost_qty = 999.99;
  if (log) {
    try {
      cost_qty = pv / (qty_target - qty) - benchmark_price * 1.0;
    } catch (const std::exception &e) {
      std::cerr << "Error calculating cost per quantity: " << e.what()
                << std::endl;
      cost_qty = 999.99;
      benchmark_price = 999.99;
    }
    if (action == "buy") {
      cost_qty *= -1;
    }
    std::cout << exec_algo << " order: " << action << " " << qty_target - qty
              << " " << sym << std::endl;
    std::cout << "Given " << time_t << " seconds: " << std::endl;
    std::cout << "Transaction cost: " << cost_qty << " per share " << std::endl;
    std::cout << "Benchmark price: " << benchmark_price << " " << std::endl;
    std::cout << "Benchmark VWAP: " << benchmark_vwap << " " << std::endl;
  }

  double penalty, pv_final;
  std::tie(penalty, pv_final) = final_liquidation(qty, action);
  try {
    cost_qty = (pv + pv_final) / (qty_target - benchmark_price);
    if (action == "buy") {
      cost_qty *= -1;
    }
  } catch (const std::exception &e) {
    cost_qty = 999.99;
    benchmark_price = 999.99;
  }

  save_record(exec_algo, sym, action, qty_target, slices, time_t,
              qty_target - qty, cost_qty, penalty, benchmark_price,
              benchmark_vwap);
}

Management::Management(const std::string &strategy, double starting_money,
                       const std::vector<std::string> &market_event_securities,
                       const std::vector<std::string> &market_event_queue,
                       const std::vector<std::string> &securities,
                       const std::string &host, const std::string &bot_id)
    : Communication(market_event_securities, securities, host,
                    generate_uuid(bot_id)),
      strategy_(strategy), starting_money_(starting_money),
      cash_balance_(starting_money), net_worth_(starting_money), host_(host),
      market_event_queue_(market_event_queue) {
  std::cout << "init management" << std::endl;
  market_dict_ = init_market_dict();
  ask_trend_ = init_trend_dict();
  bid_trend_ = init_trend_dict();

  mid_market_ = init_sec_prices();

  sec_len_ = securities.size();

  inventory_ = init_inventory();

  exIds_to_inIds_.resize(sec_len_);

  for (const auto &sec : securities_) {
    vwap_[sec] = 0.0;
    traded_volume_[sec] = 0.0;
  }
  limits_.resize(sec_len_);

  INIReader reader("/home/jovyan/SandboxEnv/InfluxSetup/db_config.ini");
  if (reader.ParseError() < 0) {
    throw std::runtime_error("Can't load influxdb config file");
  }
  db_config_.influxdb_host = reader.Get("INFLUXDB", "influxdb_host", "UNKNOWN");
  db_config_.port = reader.GetInteger("INFLUXDB", "influxdb_port", 8086);
  db_config_.org = reader.Get("INFLUXDB", "influxdb_org", "UNKNOWN");
  db_config_.token = reader.Get("BOTINFLUXDB", "bot_influxdb_token", "UNKNOWN");
  db_config_.bucket =
      reader.Get("BOTINFLUXDB", "bot_influxdb_bucket", "UNKNOWN");
  db_config_.url = "http://" + db_config_.influxdb_host + ":" +
                   std::to_string(db_config_.port);
}