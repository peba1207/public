using namespace std;
#include <atomic>
#include <thread>
#include <mutex>

bool tas(atomic<bool> &x, memory_order MEM){
	bool expected = false;
	bool desired = true;
	return x.compare_exchange_strong(expected, desired, MEM);
}

int fai(atomic<int> &x, int amount, memory_order MEM){
	return x.fetch_add(amount, MEM);
}

template <typename T>
	bool cas(atomic<T> &x, T expected, T desired, memory_order MEM){
	T expected_ref = expected;
	return x.compare_exchange_strong(expected_ref, desired, MEM);
}
template <typename T>
	T vcas(atomic<T> &x, T expected, T desired, memory_order MEM){
	T expected_ref = expected;
	x.compare_exchange_strong(expected_ref, desired, MEM);
	return expected_ref;
}


//https://canvas.colorado.edu/courses/142986/files?preview=85479469