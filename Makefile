CXX = g++
CXXFLAGS = -Wall -I./include -I/usr/include/mysql/
SOURCE = ./src/dbInteractions.c ./src/initConnection.c ./src/twoPhase.c main.cpp
TARGET = ./build/ddbs
LDLIBS = -lmariadb

all:
	mkdir -p build && $(CXX) $(CXXFLAGS) $(SOURCE) -o $(TARGET) $(LDLIBS)

clean:
	rm -f $(TARGET)