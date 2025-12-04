#ifndef EXECUTIONBOT_H
#define EXECUTIONBOT_H

#include "Management.h"

class ExecutionBot : public Management {
 public:
  ExecutionBot(std::string strategy, double starting_money,
               std::vector<std::string> market_event_securities,
               std::vector<std::string> market_event_queue,
               std::vector<std::string> securities, std::string host,
               std::string bot_id);
  virtual ~ExecutionBot() = default;

  void start_task(std::string sym, std::string action, int size);
  void task_complete(double pv, int qty, double time_t, int slices);
  std::pair<double, int> aggressive_orders(int qty, std::string action,
                                           int exec_t = 2, bool log = true);
  std::pair<double, int> final_liquidation(int qty, std::string action,
                                           int exec_t = 30);
  std::pair<double, int> twap_orders(int qty, std::string action, int n_slices,
                                     int exec_t = 3);

 protected:
  std::unordered_map<std::string, std::string> stat_;
  double penalty_ = 0.125;
};

#endif