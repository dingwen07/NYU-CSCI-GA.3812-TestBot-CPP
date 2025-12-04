#include "Communication.h"

Communication::Communication(
    const std::vector<std::string>& market_event_securities,
    const std::vector<std::string>& securities, const std::string& host,
    const std::string& bot_id)
    : market_event_securities_(market_event_securities),
      securities_(securities),
      host_(host),
      bot_id_(bot_id) {
  std::cout << "init communication" << std::endl;
  std::string conn_str = "amqp://guest:guest@" + host_ + ":5672";

  std::cout << "Connecting to AMQP server at " << conn_str << std::endl;

  try {
    conn_l1_ = AmqpClient::Channel::CreateFromUri(conn_str);
    conn_l2_ = AmqpClient::Channel::CreateFromUri(conn_str);
    conn_trade_ = AmqpClient::Channel::CreateFromUri(conn_str);
    conn_ack_ = AmqpClient::Channel::CreateFromUri(conn_str);
    conn_clearing_ = AmqpClient::Channel::CreateFromUri(conn_str);
    conn2_ = AmqpClient::Channel::CreateFromUri(conn_str);
  } catch (const AmqpClient::AmqpException& e) {
    std::cerr << "Error connecting to AMQP server: " << e.what() << std::endl;
    throw;
  }

  // Declare orders_pb exchange
  conn2_->DeclareExchange("orders_pb",
                          AmqpClient::Channel::EXCHANGE_TYPE_DIRECT);
}

Communication::~Communication() {
  terminate_ = true;
  for (auto& thread : l1_consumer_threads_) {
    if (thread.joinable()) {
      thread.join();
    }
  }
  for (auto& thread : l2_consumer_threads_) {
    if (thread.joinable()) {
      thread.join();
    }
  }
  for (auto& thread : trade_consumer_threads_) {
    if (thread.joinable()) {
      thread.join();
    }
  }
  if (ack_consumer_thread_.joinable()) {
    ack_consumer_thread_.join();
  }
  if (clearing_consumer_thread_.joinable()) {
    clearing_consumer_thread_.join();
  }
}

void Communication::start() {
  std::cout << "[start] Beginning consumer setup." << std::endl;

  struct ConsumerInfo {
    std::string tag;
    std::string key;
  };

  std::vector<ConsumerInfo> l1_consumers;
  std::vector<ConsumerInfo> l2_consumers;
  std::vector<ConsumerInfo> trade_consumers;
  ConsumerInfo ack_consumer;
  ConsumerInfo clearing_consumer;

  // Declare exchanges for L1
  std::cout << "[start] Setting up L1..." << std::endl;
  conn_l1_->DeclareExchange("L1", AmqpClient::Channel::EXCHANGE_TYPE_DIRECT);
  for (const auto& sym : market_event_securities_) {
    std::string queue_name = conn_l1_->DeclareQueue("", false, false, true, true);
    queue_l1_.push_back(queue_name);
    conn_l1_->BindQueue(queue_name, "L1", sym);
    std::string consumer_tag = conn_l1_->BasicConsume(queue_name, "", true);
    // l1_consumer_threads_.emplace_back(&Communication::on_receive_l1, this,
    //                                   consumer_tag, sym);
    l1_consumers.push_back({consumer_tag, sym});
  }

  // Declare exchanges for L2
  std::cout << "[start] Setting up L2..." << std::endl;
  conn_l2_->DeclareExchange("L2", AmqpClient::Channel::EXCHANGE_TYPE_DIRECT);
  for (const auto& sym : market_event_securities_) {
    std::string queue_name = conn_l2_->DeclareQueue("", false, false, true, true);
    queue_l2_.push_back(queue_name);
    conn_l2_->BindQueue(queue_name, "L2", sym);
    std::string consumer_tag = conn_l2_->BasicConsume(queue_name, "", true);
    // l2_consumer_threads_.emplace_back(&Communication::on_receive_l2, this,
    //                                   consumer_tag, sym);
    l2_consumers.push_back({consumer_tag, sym});
  }

  // Declare exchanges for trades
  std::cout << "[start] Setting up Trades..." << std::endl;
  conn_trade_->DeclareExchange("trade_data",
                         AmqpClient::Channel::EXCHANGE_TYPE_DIRECT);
  for (const auto& sym : securities_) {
    std::string queue_name = conn_trade_->DeclareQueue("", false, false, true, true);
    queue_trade_.push_back(queue_name);
    conn_trade_->BindQueue(queue_name, "trade_data", sym);
    std::string consumer_tag = conn_trade_->BasicConsume(queue_name, "", true);
    // trade_consumer_threads_.emplace_back(&Communication::on_receive_trade,
    // this,
    //                                      consumer_tag, sym);
    trade_consumers.push_back({consumer_tag, sym});
  }

  // Declare ACK
  std::cout << "[start] Setting up ACK..." << std::endl;
  conn_ack_->DeclareExchange("ACK", AmqpClient::Channel::EXCHANGE_TYPE_DIRECT);
  std::string ack_queue_name =
      conn_ack_->DeclareQueue("", false, false, true, true);
  queue_acks_ = ack_queue_name;
  conn_ack_->BindQueue(ack_queue_name, "ACK", bot_id_);
  ack_consumer.tag = conn_ack_->BasicConsume(ack_queue_name, "", true);
  // ack_consumer_thread_ = std::thread(&Communication::on_receive_ack, this,
  //                                    ack_consumer_tag, bot_id_);
  ack_consumer.key = bot_id_;

  // Declare Clearing
  std::cout << "[start] Setting up Clearing..." << std::endl;
  conn_clearing_->DeclareExchange("Clearing", AmqpClient::Channel::EXCHANGE_TYPE_DIRECT);
  std::string clearing_queue_name =
      conn_clearing_->DeclareQueue("", false, false, true, true);
  queue_clearing_ = clearing_queue_name;
  conn_clearing_->BindQueue(clearing_queue_name, "Clearing", bot_id_);
  clearing_consumer.tag = conn_clearing_->BasicConsume(clearing_queue_name, "", true);
  // clearing_consumer_thread_ =
  // std::thread(&Communication::on_receive_clearing,
  //                                         this, clearing_consumer_tag,
  //                                         bot_id_);
  clearing_consumer.key = bot_id_;

  std::cout << "[start] Launching consumer threads..." << std::endl;

  for (const auto& info : l1_consumers) {
    l1_consumer_threads_.emplace_back(&Communication::on_receive_l1, this,
                                      info.tag, info.key);
  }
  for (const auto& info : l2_consumers) {
    l2_consumer_threads_.emplace_back(&Communication::on_receive_l2, this,
                                      info.tag, info.key);
  }
  for (const auto& info : trade_consumers) {
    trade_consumer_threads_.emplace_back(&Communication::on_receive_trade, this,
                                         info.tag, info.key);
  }

  ack_consumer_thread_ = std::thread(&Communication::on_receive_ack, this,
                                     ack_consumer.tag, ack_consumer.key);
  clearing_consumer_thread_ =
      std::thread(&Communication::on_receive_clearing, this,
                  clearing_consumer.tag, clearing_consumer.key);

  std::cout << "[start] All consumer threads launched. Exiting start()."
            << std::endl;
}

void Communication::on_receive_l1(const std::string& consumer_tag,
                                  const std::string& security_symbol) {
  while (!terminate_) {
    AmqpClient::Envelope::ptr_t envelope;
    try {
      bool message_received =
          conn_l1_->BasicConsumeMessage(consumer_tag, envelope, 100);
      if (message_received && envelope && envelope->Message()) {
        std::string body = envelope->Message()->Body();
        if (body.empty() || body.size() > 10000) {
          std::cerr << "Invalid L1 message size: " << body.size() << std::endl;
          continue;
        }

        // std::cout << "Received L1 message for " << security_symbol << ": "
        //           << body << std::endl;
      }
    } catch (const AmqpClient::AmqpException& e) {
      std::cerr << "AMQP Exception in L1 consumer: " << e.what() << std::endl;
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
    } catch (const std::exception& e) {
      std::cerr << "Exception in L1 consumer: " << e.what() << std::endl;
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
  }
}

void Communication::on_receive_l2(const std::string& consumer_tag,
                                  const std::string& security_symbol) {
  std::cout << "[Thread " << security_symbol << "] L2 consumer loop started."
            << std::endl;

  while (!terminate_) {
    AmqpClient::Envelope::ptr_t envelope;
    bool message_received = false;
    try {
      message_received =
          conn_l2_->BasicConsumeMessage(consumer_tag, envelope, 100);
    } catch (const AmqpClient::AmqpException& e) {
      std::cerr << "[Thread " << security_symbol
                << "] AMQP Exception: " << e.what() << std::endl;
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      continue;
    } catch (const std::exception& e) {
      std::cerr << "[Thread " << security_symbol << "] Exception: " << e.what()
                << std::endl;
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      continue;
    }

    if (message_received && envelope && envelope->Message()) {
      std::cout << "[Thread " << security_symbol << "] Received a message!"
                << std::endl;
      
      const AmqpClient::BasicMessage::ptr_t& message = envelope->Message();
      if (!message) {
        std::cerr << "[Thread " << security_symbol << "] Message pointer is null" << std::endl;
        continue;
      }

      std::string body;
      
      try {
        body = message->Body();

        if (body.empty()) {
          std::cerr << "[Thread " << security_symbol << "] Received empty message"
                    << std::endl;
          continue;
        }

        if (body.size() > 10000) {  // Reasonable max size for L2 data
          std::cerr << "[Thread " << security_symbol
                    << "] Message too large: " << body.size() << " bytes"
                    << std::endl;
          continue;
        }
      } catch (const std::exception& e) {
        std::cerr << "[Thread " << security_symbol << "] Exception: " << e.what()
                  << std::endl;
        continue;
      }

      std::cout << "[Thread " << security_symbol << "] Received message of "
                << body.size() << " bytes" << std::endl;

      L2Data l2_data;
      try {
        if (!l2_data.ParseFromArray(body.data(),
                                    static_cast<int>(body.size()))) {
          std::cerr << "[Thread " << security_symbol
                    << "] Failed to parse protobuf message" << std::endl;
          std::cerr << "First 20 bytes: ";
          for (size_t i = 0; i < std::min(body.size(), size_t(20)); ++i) {
            std::cerr << std::hex << (unsigned char)body[i] << " ";
          }
          std::cerr << std::dec << std::endl;
          continue;
        }
      } catch (const std::exception& e) {
        std::cerr << "Error parsing L2 message for " << security_symbol << ": "
                  << e.what() << std::endl;
        continue;
      }

      if (l2_data.symb().empty() || l2_data.symb() != security_symbol) {
        std::cerr << "[Thread " << security_symbol
                  << "] Invalid symbol in message: '" << l2_data.symb() << "'"
                  << std::endl;
        continue;
      }

      std::cout << "L2 [Thread " << security_symbol
                << "] Parsed message for symbol: " << l2_data.symb()
                << std::endl;

      std::unordered_map<std::string, std::variant<float, std::string>> tob;
      tob["symb"] = l2_data.symb();  // Store as string
      std::vector<float> ask_prices = {
          l2_data.l1askprice(), l2_data.l2askprice(), l2_data.l3askprice(),
          l2_data.l4askprice(), l2_data.l5askprice()};
      std::vector<float> bid_prices = {
          l2_data.l1bidprice(), l2_data.l2bidprice(), l2_data.l3bidprice(),
          l2_data.l4bidprice(), l2_data.l5bidprice()};
      std::vector<float> ask_sizes = {l2_data.l1asksize(), l2_data.l2asksize(),
                                      l2_data.l3asksize(), l2_data.l4asksize(),
                                      l2_data.l5asksize()};
      std::vector<float> bid_sizes = {l2_data.l1bidsize(), l2_data.l2bidsize(),
                                      l2_data.l3bidsize(), l2_data.l4bidsize(),
                                      l2_data.l5bidsize()};
      for (size_t i = 0; i < market_event_queue_.size() && i < 5; ++i) {
        const std::string& level = market_event_queue_[i];
        tob[level + "AskPrice"] = ask_prices[i];
        tob[level + "BidPrice"] = bid_prices[i];
        tob[level + "AskSize"] = ask_sizes[i];
        tob[level + "BidSize"] = bid_sizes[i];
      }

      this->callback_for_levels(tob);
    }
  }
  std::cout << "[Thread " << security_symbol << "] L2 consumer loop finished."
            << std::endl;
}

void Communication::on_receive_trade(const std::string& consumer_tag,
                                     const std::string& security_symbol) {
  while (!terminate_) {
    AmqpClient::Envelope::ptr_t envelope;
    try {
      bool message_received =
          conn_trade_->BasicConsumeMessage(consumer_tag, envelope, 100);
      if (message_received && envelope && envelope->Message()) {
        TradeOrder trade_data;
        std::string body = envelope->Message()->Body();
        if (body.empty() || body.size() > 10000) {
          std::cerr << "Invalid Trade meessage size: " << body.size()
                    << std::endl;
          continue;
        }
        if (!trade_data.ParseFromArray(body.data(),
                                       static_cast<int>(body.size()))) {
          std::cerr << "Failed to parse Trade protobuf message" << std::endl;
          continue;
        }
        callback_for_trades(trade_data);
      }
    } catch (const AmqpClient::AmqpException& e) {
      std::cerr << "AMQP Exception in Trade consumer: " << e.what()
                << std::endl;
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      // Consider reconnection logic here
    } catch (const std::exception& e) {
      std::cerr << "Exception in Trade consumer: " << e.what() << std::endl;
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
  }
}

void Communication::on_receive_ack(const std::string& consumer_tag,
                                   const std::string& security_symbol) {
  while (!terminate_) {
    AmqpClient::Envelope::ptr_t envelope;

    try {
      bool message_received =
          conn_ack_->BasicConsumeMessage(consumer_tag, envelope, 100);
      if (message_received && envelope && envelope->Message()) {
        aM aMobj;
        std::string body = envelope->Message()->Body();
        if (body.empty() || body.size() > 10000) {
          std::cerr << "Invalid ACK meessage size: " << body.size()
                    << std::endl;
          continue;
        }
        if (!aMobj.ParseFromArray(body.data(), static_cast<int>(body.size()))) {
          std::cerr << "Failed to parse ACK protobuf message" << std::endl;
          continue;
        }
        callback_for_acks(aMobj);
      }
    } catch (const AmqpClient::AmqpException& e) {
      std::cerr << "AMQP Exception in ACK consumer: " << e.what() << std::endl;
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      // Consider reconnection logic here
    } catch (const std::exception& e) {
      std::cerr << "Exception in ACK consumer: " << e.what() << std::endl;
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
  }
}

void Communication::on_receive_clearing(const std::string& consumer_tag,
                                        const std::string& security_symbol) {
  while (!terminate_) {
    AmqpClient::Envelope::ptr_t envelope;
    try {
      bool message_received =
          conn_clearing_->BasicConsumeMessage(consumer_tag, envelope, 100);
      if (message_received && envelope && envelope->Message()) {
        Clearing clearing_obj;
        std::string body = envelope->Message()->Body();
        if (body.empty() || body.size() > 10000) {
          std::cerr << "Invalid clearing message size: " << body.size()
                    << std::endl;
          continue;
        }
        if (!clearing_obj.ParseFromArray(body.data(),
                                         static_cast<int>(body.size()))) {
          std::cerr << "Failed to parse Clearing protobuf message" << std::endl;
          continue;
        }
        callback_for_clearing(clearing_obj);
      }
    } catch (const AmqpClient::AmqpException& e) {
      std::cerr << "AMQP Exception in Clearing consumer: " << e.what()
                << std::endl;
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
    } catch (const std::exception& e) {
      std::cerr << "Exception in Clearing consumer: " << e.what() << std::endl;
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
  }
}

OrderBody Communication::parse_order(
    const std::map<std::string, std::string>& order_map) {
  OrderBody order_body;
  try {
    order_body.set_symb(order_map.at("symb"));
    order_body.set_price(std::stof(order_map.at("price")));
    order_body.set_origqty(std::stof(order_map.at("origQty")));
    order_body.set_orderno(std::stoi(order_map.at("orderNo")));
    order_body.set_remainingqty(std::stof(order_map.at("remainingQty")));
    order_body.set_status(order_map.at("status"));
    order_body.set_action(order_map.at("action"));
    order_body.set_side(order_map.at("side"));
    order_body.set_strategy(order_map.at("strategy"));
    order_body.set_senderid(bot_id_);

    if (order_map.find("FOK") != order_map.end()) {
      order_body.set_fok(std::stoi(order_map.at("FOK")));
    }

    if (order_map.find("AON") != order_map.end()) {
      order_body.set_aon(std::stoi(order_map.at("AON")));
    }
  } catch (const std::invalid_argument& e) {
    std::cerr << "STO_ PARSE ERROR: Invalid argument. Check for non-numeric "
                 "strings. Details: "
              << e.what() << std::endl;
    throw;  // Re-throw to signal that parsing failed
  } catch (const std::out_of_range& e) {
    std::cerr << "STO_ PARSE ERROR: Out of range. The number is too large or "
                 "small. Details: "
              << e.what() << std::endl;
    throw;  // Re-throw
  }

  return order_body;
}

void Communication::send_order(
    const std::map<std::string, std::string>& order) {
  OrderBody order_body = parse_order(order);
  conn2_->BasicPublish(
      "orders_pb", order_body.symb(),
      AmqpClient::BasicMessage::Create(order_body.SerializeAsString()));
}

void Communication::cancel_order(
    const std::map<std::string, std::string>& order) {
  OrderBody order_body = parse_order(order);
  order_body.set_action("D");
  conn2_->BasicPublish(
      "orders_pb", order_body.symb(),
      AmqpClient::BasicMessage::Create(order_body.SerializeAsString()));
}

void Communication::callback_for_levels(
    std::unordered_map<std::string, std::variant<float, std::string>> tob) {}
void Communication::callback_for_acks(const aM& ack_obj) {}
void Communication::callback_for_clearing(const Clearing& clearing_obj) {}
void Communication::callback_for_trades(const TradeOrder& trade_obj) {}