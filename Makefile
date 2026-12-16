CXX = g++
CXXFLAGS = -Wall -I./include -I/usr/include/mysql/
SOURCE = ./src/dbInteractions.cpp ./src/initConnection.cpp ./src/twoPhase.cpp main.cpp
TARGET = ./build/ddbs
LDLIBS = -lmariadb

all:
	mkdir -p build && $(CXX) $(CXXFLAGS) $(SOURCE) -o $(TARGET) $(LDLIBS)

clean:
	rm -f $(TARGET)