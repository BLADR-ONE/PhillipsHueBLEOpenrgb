# /usr/bin/make -f build.mk [worker-test-tsan]
CXXFLAGS = -std=c++17 -Wall -Wextra -Wpedantic -g -O1 -pthread
SOURCES  = main.cpp ../../src/HueWorker.cpp
DEPS     = $(SOURCES) ../../src/HueWorker.h

worker-test: $(DEPS)
	$(CXX) $(CXXFLAGS) $(SOURCES) -o $@

worker-test-tsan: $(DEPS)
	$(CXX) $(CXXFLAGS) -fsanitize=thread $(SOURCES) -o $@

clean:
	rm -f worker-test worker-test-tsan
