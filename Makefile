CXX      ?= g++
CXXFLAGS ?= -std=c++20 -O3 -mpopcnt -Wall -Wextra -Wpedantic -pthread -Iinclude

HEADERS  := $(wildcard include/mouse/*.hpp)

.PHONY: all test run clean

all: mouse

mouse: src/main.cpp $(HEADERS)
	$(CXX) $(CXXFLAGS) src/main.cpp -o mouse

test_mouse: tests/test_mouse.cpp $(HEADERS)
	$(CXX) $(CXXFLAGS) tests/test_mouse.cpp -o test_mouse

test: test_mouse
	./test_mouse

run: mouse
	./mouse --cluster --port 8080

clean:
	rm -f mouse test_mouse
