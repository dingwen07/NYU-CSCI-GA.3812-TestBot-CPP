#include "ExecutionBot.h"

#include <algorithm>

ExecutionBot::ExecutionBot(std::string strategy, double starting_money,
                           std::vector<std::string> market_event_securities,
                           std::vector<std::string> market_event_queue,
                           std::vector<std::string> securities,
                           std::string host, std::string bot_id)
    : Management(strategy, starting_money, market_event_securities,
                 market_event_queue, securities, host, bot_id) {
  std::cout << "start init" << std::endl;
  start();
}

void ExecutionBot::start_task(std::string sym, std::string action, int size) {
  double benchmark_price = 0.0;

  if (securities_.empty()) {
    throw std::runtime_error("Securities vector is empty");
  }

  std::cout << "Waiting for market data for " << sym << "..." << std::endl;
  int wait_count = 0;
  const int max_wait_seconds = 10;

  while (!mid_market_.count(sym) && wait_count < max_wait_seconds) {
    std::this_thread::sleep_for(std::chrono::seconds(1));
    wait_count++;
    std::cout << "Waiting for market data... " << wait_count << "/"
              << max_wait_seconds << std::endl;
  }

  if (mid_market_.count(sym)) {
    benchmark_price = mid_market_[sym];
  } else {
    std::cout << "mid market price for " << sym << " is not yet available"
              << std::endl;
  }
  stat_ = {{"strategy", strategy_},
           {"sym", sym},
           {"action", action},
           {"qty_target", std::to_string(size)},
           {"bp", std::to_string(benchmark_price)},
           {"vwap", std::to_string(vwap_[sym])}};
}

void ExecutionBot::task_complete(double pv, int qty, double time_t,
                                 int slices) {
  stat_["pv"] = std::to_string(pv);
  stat_["qty"] = std::to_string(qty);
  stat_["time_t"] = std::to_string(time_t);
  stat_["slices"] = std::to_string(slices);
  stop(stat_, true);
}

std::pair<double, int> ExecutionBot::final_liquidation(int qty,
                                                       std::string action,
                                                       int exec_t) {
  double penalty = 0.0;
  int pv_final = 0;
  int qty_final = 0;
  if (qty > 0) {
    std::tie(pv_final, qty_final) = aggressive_orders(qty, action, exec_t);
    penalty = penalty_ * qty;
  }
  return {penalty, pv_final};
}

std::pair<double, int> ExecutionBot::aggressive_orders(int qty,
                                                       std::string action,
                                                       int exec_t, bool log) {
  std::string sym = securities_[0];
  std::string book_side, side;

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

  double t_start = std::chrono::duration<double>(
                       std::chrono::system_clock::now().time_since_epoch())
                       .count();

  double pv = 0;

  while (qty > 0 && (std::chrono::duration<double>(
                         std::chrono::system_clock::now().time_since_epoch())
                             .count() -
                         t_start <
                     exec_t)) {
    std::vector<std::string> book_levels = market_event_queue_;
    int size = 0;
    std::vector<double> order_prices;
    std::vector<int> order_qty;
    while (size < qty && book_levels.size() > 0) {
      std::string level = book_levels.front();
      book_levels.erase(book_levels.begin());
      try {
        int level_size = market_dict_[sym][level][book_side + "Size"];
        double level_price = market_dict_[sym][level][book_side + "Price"];
        int size_level = std::min(
            qty - size,
            static_cast<int>(market_dict_[sym][level][book_side + "Size"]));
        size += size_level;
        order_prices.push_back(market_dict_[sym][level][book_side + "Price"]);
        order_qty.push_back(size_level);
      } catch (const std::exception& e) {
        std::cout << e.what() << std::endl;
      }
    }

    std::vector<std::map<std::string, std::string>> orders;
    for (int i = 0; i < order_prices.size(); i++) {
      std::map<std::string, std::string> order = {
          {"symb", sym},
          {"price", std::to_string(order_prices[i])},
          {"origQty", std::to_string(order_qty[i])},
          {"status", "A"},
          {"remainingQty", std::to_string(order_qty[i])},
          {"action", "A"},
          {"side", side},
          {"FOK", "0"},
          {"AON", "0"},
          {"strategy", strategy_},
          {"orderNo", std::to_string(internal_id_)}};
      send_order(order);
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
        pv += std::stod(order["price"]) * std::stod(order["origQty"]);
      }
    }
  }

  double cost_qty = 999.99;

  try {
    cost_qty = pv / (qty_target - qty) - benchmark_price * 1.0;
  } catch (const std::exception& e) {
    cost_qty = 999.99;
    benchmark_price = 999.99;
  }

  if (action == "buy") {
    cost_qty *= -1;
  }

  double penalty;
  int pv_final;
  std::tie(penalty, pv_final) = final_liquidation(qty, action);

  cost_qty = (pv + pv_final) / qty_target - benchmark_price;
  if (action == "buy") {
    cost_qty *= -1;
  }

  return {pv, qty};
}

std::pair<double, int> ExecutionBot::twap_orders(int qty, std::string action,
                                                 int n_slices, int exec_t) {
  std::string sym = securities_[0];
  std::string book_side, side;
  if (action == "buy") {
    book_side = "Ask";
    side = "B";
  } else {
    book_side = "Bid";
    side = "S";
  }
  double benchmark_price = mid_market_[sym];
  double benchmark_vwap = vwap_[sym];

  double pre_vwap = benchmark_vwap;

  int qty_target = qty;

  double t_start = std::chrono::duration<double>(
                       std::chrono::system_clock::now().time_since_epoch())
                       .count();

  int max_time = exec_t * n_slices;

  double pv = 0.0;

  int qty_slice = 0;

  for (int i = 0; i < n_slices; i++) {
    if (qty <= 0) break;
    double expand_rate;
    if (action == "buy") {
      if (vwap_[sym] - pre_vwap < 0)
        expand_rate = 1.2;
      else
        expand_rate = 1.0;
    } else {
      if (vwap_[sym] - pre_vwap < 0) {
        expand_rate = 1.0;
      } else {
        expand_rate = 1.2;
      }
    }

    pre_vwap = vwap_[sym];
    int target_q = qty / (n_slices - i) * expand_rate;
    qty_slice = 0;

    std::vector<std::string> book_levels = market_event_queue_;
    int size = 0;

    std::vector<double> order_prices;
    std::vector<int> order_qty;

    while (size < target_q && book_levels.size() > 0) {
      std::string level = book_levels.front();
      book_levels.erase(book_levels.begin());
      try {
        double level_size = market_dict_[sym][level][book_side + "Size"];
        double level_price = market_dict_[sym][level][book_side + "Price"];
        int size_level = std::min(
            target_q - size,
            static_cast<int>(market_dict_[sym][level][book_side + "Size"]));
        size += size_level;
        order_prices.push_back(market_dict_[sym][level][book_side + "Size"]);
        order_qty.push_back(size_level);
      } catch (const std::exception& e) {
        std::cout << e.what() << std::endl;
      }
    }

    std::vector<std::map<std::string, std::string>> orders;
    for (int j = 0; j < order_prices.size(); j++) {
      std::map<std::string, std::string> order = {
          {"symb", sym},
          {"price", std::to_string(order_prices[j])},
          {"origQty", std::to_string(order_qty[j])},
          {"status", "A"},
          {"remainingQty", std::to_string(order_qty[j])},
          {"action", "A"},
          {"side", side},
          {"FOK", "0"},
          {"AON", "0"},
          {"strategy", strategy_},
          {"orderNo", std::to_string(internal_id_)}};
      send_order(order);
      orders.push_back(order);
      internal_id_ += 1;
    }

    for (auto order : orders) {
      int in_id = std::stoi(order["orderNo"]);
      if (inIds_to_orders_confirmed_.count(in_id)) {
        order = inIds_to_orders_confirmed_[in_id];
        order["orderNo"] = inIds_to_exIds_[in_id];
        cancel_order(order);
        qty_slice += std::stoi(order["remainingQty"]);
        pv += std::stod(order["price"]) *
              (std::stod(order["origQty"]) - std::stod(order["remainingQty"]));
      } else {
        pv += std::stod(order["price"]) * std::stod(order["origQty"]);
      }
    }

    qty -= size - qty_slice;
    qty_slice += target_q - size;

    double pv_slice;

    if (max_time + t_start -
                std::chrono::duration<double>(
                    std::chrono::system_clock::now().time_since_epoch())
                    .count() <
            1 &&
        qty > 0) {
      std::tie(pv_slice, qty_slice) = aggressive_orders(qty, action);
      pv += pv_slice;
      break;
    }
  }

  double cost_qty;

  try {
    cost_qty = pv / (qty_target - qty_slice) - benchmark_price * 1.0;
  } catch (const std::exception& e) {
    cost_qty = 999.99;
    benchmark_price = 999.99;
  }

  if (action == "buy") cost_qty *= -1;

  double penalty;
  int pv_final;
  std::tie(penalty, pv_final) = final_liquidation(qty_slice, action);

  cost_qty = (pv + pv_final) / qty_target - benchmark_price;

  if (action == "buy") {
    cost_qty *= -1;
  }

  return {pv, qty};
}