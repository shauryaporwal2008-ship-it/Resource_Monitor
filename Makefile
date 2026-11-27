CXX := g++
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra
LDLIBS := -lncurses

all: resource_monitor

resource_monitor: main.cpp
	$(CXX) $(CXXFLAGS) main.cpp -o resource_monitor $(LDLIBS)

clean:
	rm -f resource_monitor resource_log.csv

.PHONY: all clean
