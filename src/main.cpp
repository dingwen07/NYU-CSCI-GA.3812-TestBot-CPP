
#include <chrono>
#include <iostream>
#include <string>
#include <vector>

#include "ExecutionBot.h"

struct Config {
  std::string strategy = "TWAP";
  std::string symbol = "ZBH0:MBO";
  std::string action = "buy";
  int size = 100;
  int max_time = 120;
  std::string username = "test";
  std::string password = "test";
  std::string bot_id = "text";
};

void print_usage(const std::string& program_name) {
  std::cout
      << "Usage: " << program_name << " [options]\n"
      << "Options:\n"
      << "  --strategy <strategy>     Trading strategy (default: TWAP)\n"
      << "  --symbol <symbol>         Trading symbol (default: ZBH0:MBO)\n"
      << "  --action <action>         Action: buy or sell (default: buy)\n"
      << "  --size <size>             Order size (default: 100)\n"
      << "  --maxtime <time>          Maximum execution time in seconds "
         "(default: 120)\n"
      << "  --username <username>     Username (default: test)\n"
      << "  --password <password>     Password (default: test)\n"
      << "  --bot_id <id>             Bot ID (default: text)\n"
      << "  --help                    Show this help message\n";
}

Config parse_arguments(int argc, char* argv[]) {
  Config config;

  for (int i = 1; i < argc; ++i) {
    std::string arg = argv[i];

    if (arg == "--help") {
      print_usage(argv[0]);
      std::exit(0);
    } else if (arg == "--strategy" && i + 1 < argc) {
      config.strategy = argv[++i];
    } else if (arg == "--symbol" && i + 1 < argc) {
      config.symbol = argv[++i];
    } else if (arg == "--action" && i + 1 < argc) {
      config.action = argv[++i];
    } else if (arg == "--size" && i + 1 < argc) {
      config.size = std::stoi(argv[++i]);
    } else if (arg == "--maxtime" && i + 1 < argc) {
      config.max_time = std::stoi(argv[++i]);
    } else if (arg == "--username" && i + 1 < argc) {
      config.username = argv[++i];
    } else if (arg == "--password" && i + 1 < argc) {
      config.password = argv[++i];
    } else if (arg == "--bot_id" && i + 1 < argc) {
      config.bot_id = argv[++i];
    } else {
      std::cerr << "Unknown argument: " << arg << std::endl;
      print_usage(argv[0]);
      std::exit(1);
    }
  }

  return config;
}

int main(int argc, char* argv[]) {
  try {
    Config config = parse_arguments(argc, argv);

    std::cout << "Starting ExecutionBot with configuration:" << std::endl;
    std::cout << "  Strategy: " << config.strategy << std::endl;
    std::cout << "  Symbol: " << config.symbol << std::endl;
    std::cout << "  Action: " << config.action << std::endl;
    std::cout << "  Size: " << config.size << std::endl;
    std::cout << "  Max Time: " << config.max_time << " seconds" << std::endl;
    std::cout << "  Bot ID: " << config.bot_id << std::endl;

    std::vector<std::string> market_event_securities = {config.symbol};
    std::vector<std::string> market_event_queue = {"L1", "L2", "L3", "L4",
                                                   "L5"};
    std::vector<std::string> securities = market_event_securities;
    std::string host = "localhost";
    std::string strategy = config.strategy;
    std::string bot_id = config.bot_id;
    double starting_money = 1000000000.0;
    double start_t = std::chrono::duration<double>(
                         std::chrono::system_clock::now().time_since_epoch())
                         .count();

    std::cout << start_t << std::endl;

    ExecutionBot exec_bot =
        ExecutionBot(strategy, starting_money, market_event_securities,
                     market_event_queue, securities, host, bot_id);

    std::cout << "Finish init" << std::endl;

    exec_bot.start_task(config.symbol, config.action, config.size);

    int pv = 0;
    int qty = 0;
    int num_slices = 10;
    std::tie(pv, qty) =
        exec_bot.twap_orders(config.size, config.action, num_slices,
                             static_cast<int>(config.max_time / num_slices));

    double end_t = std::chrono::duration<double>(
                       std::chrono::system_clock::now().time_since_epoch())
                       .count();

    exec_bot.task_complete(pv, qty, end_t - start_t, num_slices);

  } catch (const std::exception& e) {
    std::cout << e.what() << std::endl;
  }
}