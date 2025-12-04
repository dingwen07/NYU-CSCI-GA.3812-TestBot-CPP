#ifndef MANAGEMENT_H
#define MANAGEMENT_H

#include <algorithm>
#include <chrono>
#include <unordered_map>

#include "Communication.h"

using LevelMap =
    std::unordered_map<std::string, std::unordered_map<std::string, double>>;
using MarketDict = std::unordered_map<std::string, LevelMap>;
using TrendDict =
    std::unordered_map<std::string, std::unordered_map<std::string, int>>;
using PriceMap = std::unordered_map<std::string, double>;
using InventoryMap = std::unordered_map<std::string, double>;

struct LimitSettings {
  int time_delay = -1;
  int inventory_limit = 1000000;
  int orders_outstanding_limit = 1000000;
  int orders_send_limit = 1000000;
  bool shut_down = false;
};

struct DbConfig {
  std::string influxdb_host;
  int port;
  std::string org;
  std::string token;
  std::string bucket;
  std::string url;
};

class Management : public Communication {
 public:
  Management(const std::string& strategy, double starting_money,
             const std::vector<std::string>& market_event_securities,
             const std::vector<std::string>& market_event_queue,
             const std::vector<std::string>& securities,
             const std::string& host, const std::string& bot_id);

  virtual ~Management() = default;

 protected:
  std::string generate_uuid(std::string bot_id);
  MarketDict init_market_dict();
  TrendDict init_trend_dict();
  PriceMap init_sec_prices();
  InventoryMap init_inventory();
  void save_order_being_sent(std::map<std::string, std::string> order);
  int get_sec_idx(const std::string& symb);
  bool check_condition(const std::string& symb);
  bool management_send_order(std::map<std::string, std::string> order);
  void update_with_trade(const TradeOrder& trade_obj, int side, int ex_id);
  void update_inventory(const std::string& symb, double size);
  void update_cash(const int size, const double price);
  void update_order_remain(const int ex_id, const int size,
                           const std::string& symb);
  void update_inventory_value();
  void update_networth();
  std::pair<int, int> condition_to_accept_trade(const TradeOrder& trade_obj);
  void callback_for_trades(const TradeOrder& trade_obj) override;
  void update_with_ack(const aM& ack_obj);
  void callback_for_acks(const aM& ack_obj) override;
  void update_trend(TrendDict& trend_dict, std::string symbol,
                    std::string level, double old_price, double new_price);
  void update_market_dict(
      std::unordered_map<std::string, std::variant<float, std::string>> tob);
  void update_latest_level_data(
      std::unordered_map<std::string, std::variant<float, std::string>> tob);
  void callback_for_levels(
      std::unordered_map<std::string, std::variant<float, std::string>> tob)
      override;
  void callback_for_clearing(const Clearing& clearing_obj) override;
  std::pair<double, int> final_order(int qty, std::string action,
                                     int exec_t = 2);
  void stop(std::unordered_map<std::string, std::string> stat,
            bool log = false);
  std::pair<double, double> final_liquidation(double qty, std::string action,
                                              int exec_t = 30);
  void save_record(std::string exec_algo, std::string sym, std::string action,
                   int qty, int slices, double time_t, int qty_exec, double tc,
                   double penalty, double bp, double vwap);

  std::string host_;
  //   std::string bot_id_;
  const std::vector<std::string> market_event_queue_;
  MarketDict market_dict_;
  TrendDict ask_trend_;
  TrendDict bid_trend_;
  PriceMap mid_market_;
  int sec_len_;
  InventoryMap inventory_;
  std::string strategy_;
  double starting_money_;
  double cash_balance_;
  double net_worth_;
  std::unordered_map<
      std::string,
      std::unordered_map<std::string, std::variant<float, std::string>>>
      latest_level_data_;
  std::vector<std::unordered_map<int, int>> exIds_to_inIds_;
  std::unordered_map<int, int> inIds_to_exIds_;
  std::unordered_map<int, std::map<std::string, std::string>>
      inIds_to_orders_sent_;
  std::unordered_map<int, std::map<std::string, std::string>>
      inIds_to_orders_confirmed_;

  std::unordered_map<std::string, double> vwap_;
  std::unordered_map<std::string, double> traded_volume_;

  std::vector<LimitSettings> limits_;

  DbConfig db_config_;

  double previous_order_time_ = 0.0;
  double inventory_value_ = 0.0;
  int internal_id_ = 0;
  std::unordered_map<std::string, double> value_point_ = {
      {"GE", 25},   {"ZT", 2000}, {"ZF", 1000}, {"ZN", 1000},
      {"TN", 1000}, {"ZB", 1000}, {"UB", 1000}, {"GC", 10}};
  double margin_ = 1.0;
  double penalty_ = 0.125;
};

#endif  // MANAGEMENT_H