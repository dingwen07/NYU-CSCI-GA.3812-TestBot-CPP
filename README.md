# 📈 C++ High-Frequency Trading Bot Engine

Welcome! This repository contains a C++ implementation of a trading bot, ported from an original Python version. By leveraging the speed of C++, this version is designed for efficiency and low-latency operations. 🚀

This project includes the C++ counterparts for `Communication.py`, `Management.py`, and `ExecutionBot.py`.

---

## ✅ Prerequisites

Before you begin, please ensure you have the following services installed and running, as they are essential for the bot to function correctly:

* **RabbitMQ Server**: Used for message queuing and communication between components.
* **InfluxDB Server**: Used for storing time-series data, like market data or trade logs.
* A companion script (e.g., `replay_agent`) to publish messages to the RabbitMQ queue.

Other dependent libraries have been handled in `build.sh` and `CmakeLists.txt`, which includes:
* cmake
* protoc
* librabbitmq-dev
* libboost
* SimpleAmqpClient
* cpr
* ...
---

## 🚀 Getting Started

Follow these simple steps to get the bot compiled and ready to go.

### 1. Build the project

```bash
./build.sh
```

### 2. Execution

```bash
./run_bots.sh
```

