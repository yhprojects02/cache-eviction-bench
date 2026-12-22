CXX ?= g++
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra -pthread

.PHONY: all test run clean

all: cache-eviction-bench

cache-eviction-bench: src/main.cpp src/engine.hpp src/presets.hpp
	$(CXX) $(CXXFLAGS) -o cache-eviction-bench src/main.cpp

test: tests/bench_test.cpp src/engine.hpp src/presets.hpp
	$(CXX) $(CXXFLAGS) -o bench_test tests/bench_test.cpp
	./bench_test

run: cache-eviction-bench
	./cache-eviction-bench

clean:
	rm -f cache-eviction-bench bench_test
