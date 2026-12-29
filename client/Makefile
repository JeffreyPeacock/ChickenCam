CXXFLAGS ?= -O2
CXXFLAGS += -std=c++17 -Wall -Wextra -pthread

camclient: camclient.cpp
	$(CXX) $(CXXFLAGS) -o $@ $<

test: camclient
	python3 test_camclient.py

clean:
	rm -f camclient

.PHONY: test clean
