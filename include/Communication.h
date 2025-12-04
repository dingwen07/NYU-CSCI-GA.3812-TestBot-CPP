#ifndef COMMUNICATION_H
#define COMMUNICATION_H

#include <iostream>
#include <map>
#include <string>
#include <thread>
#include <variant>
#include <vector>

#include "SimpleAmqpClient/SimpleAmqpClient.h"
#include "test.pb.h"

class Communication {
 public:
  Communication(const std::vector<std::string>& market_event_securities,
                const std::vector<std::string>& securities,
                const std::string& host, const std::string& bot_id);

  virtual ~Communication();

  void start();

  //  protected:
  std::vector<std::string> market_event_securities_;
  std::vector<std::string> securities_;
  std::string host_;
  std::string bot_id_;

  bool terminate_ = false;

  const std::vector<std::string> market_event_queue_ = {"L1", "L2", "L3", "L4",
                                                        "L5"};

  AmqpClient::Channel::ptr_t conn_l1_;
  AmqpClient::Channel::ptr_t conn_l2_;
  AmqpClient::Channel::ptr_t conn_trade_;
  AmqpClient::Channel::ptr_t conn_ack_;
  AmqpClient::Channel::ptr_t conn_clearing_;

  AmqpClient::Channel::ptr_t conn2_;

  std::vector<std::string> queue_l1_;
  std::vector<std::thread> l1_consumer_threads_;

  std::vector<std::string> queue_l2_;
  std::vector<std::thread> l2_consumer_threads_;

  std::vector<std::string> queue_trade_;
  std::vector<std::thread> trade_consumer_threads_;

  std::string queue_acks_;
  std::thread ack_consumer_thread_;

  std::string queue_clearing_;
  std::thread clearing_consumer_thread_;

  virtual void callback_for_levels(
      std::unordered_map<std::string, std::variant<float, std::string>> tob);
  virtual void callback_for_acks(const aM& ack_obj);
  virtual void callback_for_clearing(const Clearing& clearing_obj);
  virtual void callback_for_trades(const TradeOrder& trade_obj);

  OrderBody parse_order(const std::map<std::string, std::string>& order_map);
  void send_order(const std::map<std::string, std::string>& order);
  void cancel_order(const std::map<std::string, std::string>& order);

 private:
  void on_receive_l1(const std::string& consumer_tag,
                     const std::string& security_symbol);
  void on_receive_l2(const std::string& consumer_tag,
                     const std::string& security_symbol);
  void on_receive_trade(const std::string& consumer_tag,
                        const std::string& security_symbol);
  void on_receive_ack(const std::string& consumer_tag,
                      const std::string& security_symbol);
  void on_receive_clearing(const std::string& consumer_tag,
                           const std::string& security_symbol);
};

#endif  // COMMUNICATION_H