all: main

main: main.cpp
	g++ main.cpp -latomic -pthread -O3 -std=c++2a -g -o main 
