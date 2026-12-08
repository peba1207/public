#include <iostream>
#include <string>
#include "getopt.h"
#include <fstream>
#include <vector>
#include <thread>
#include <set>
#include <ctime>
#include <atomic>
#include <barrier>
#include "primitives.h"
#include <mutex>
#include <cstring>
/*Implement several concurrent stack and queue algorithms, including a SGL stack and queue, the Treiber stack, and the M&S queue. You must also implement one of the following: (1) all the above stacks with an elimination, (2) a flat-combining stack and queue, (3) all of the above data structures with memory reclamation (if you do not chose this option, your implementations are allowed to leak memory). For an additional 50 pts you may complete two options and for an additional 75 points you may complete all three options. Your write-up should include experimental explorations of data structure throughput across varying thread counts, and validation of correct reclamation if this option is chosen.*/



using namespace std;
barrier<>* bar;
struct timespec startTime, endTime;

//let -1 represent NULL

//https://canvas.colorado.edu/courses/142986/files?preview=86125926  
class Stack{
	public:
	virtual void push(int val){};
	virtual int pop(){return -1;}
};


class SGLStack: public Stack{
	public:
	struct Node{
		Node(int v){val = v;}		
		int val;
		Node* down = nullptr;
	};
	SGLStack(){
		cout<<"Initializing SGL Stack"<<endl;
		 lk = new mutex();
	}
	void push(int val) override{
		Node* n = new Node(val);
		lk->lock();
		n->down = top;
		top = n;
		lk->unlock();
	}

	int pop() override{
		lk->lock();
		if(top == nullptr){lk->unlock();return -1;}
		int v = top->val;
		Node* old = top;
		top = top->down;
		delete old; 
		lk->unlock();
		return v;
	}
	private:
	mutex* lk;
	Node* top = nullptr;
};

class TStack:public Stack{
	public:
	struct Node{
		Node(int v){val.store(v);}		
		atomic<int> val;
		atomic<Node*> down = nullptr;
	};
	struct cnt_ptr{
		cnt_ptr(Node* pointer, int num){
			ptr = pointer;
			cnt = num;
		}
		Node* ptr;
		int cnt;
	};

	TStack(){cout<<"Initializing Treiber Stack"<<endl;}

	void push(int val) override{
		Node* n = new Node(val);
		cnt_ptr t = cnt_ptr(nullptr, 0);
		do{
			t = top.load(memory_order_acquire);
			n->down.store(t.ptr);
		}while(!cas(top,t,cnt_ptr(n,t.cnt+1),memory_order_acq_rel));
	}

	int pop() override{
		cnt_ptr t = cnt_ptr(nullptr,0);
		Node* n;
		int v;
		do{
			t = top.load(memory_order_acquire);
			if(t.ptr==nullptr){return -1;}
			n = t.ptr->down.load();
			v = t.ptr->val.load();
		}while(!cas(top,t,cnt_ptr(n,t.cnt+1),memory_order_acq_rel));
		delete t.ptr;
		return v;
	}
	private:
	atomic<cnt_ptr> top = cnt_ptr(nullptr, 0);
};

class Queue{
	public:
	virtual void enqueue(int val){}
	virtual int dequeue(){return -1;}
};

class SGLQueue:public Queue{
	public:
	struct Node{
		Node(int v){val = v;}		
		int val;
		Node* down = nullptr;
	};
	SGLQueue(){cout<<"Initializing SGL Queue"<<endl;}
	void enqueue(int val){
		Node* n = new Node(val);
		lk->lock();
		if(tail){
			tail->down = n;
		}else{
			head = n;
		}
		tail = n;
		lk->unlock();
	}
	int dequeue(){
		lk->lock();
		if(!head){
			tail=nullptr;
			lk->unlock(); 
			return -1;
		}
		int val = head->val;
		Node* old = head;
		head = head->down;
		delete old;
		if(!head) tail = nullptr;
		lk->unlock();
		return val;
	}
	Node* tail = nullptr;
	Node* head = nullptr;
	mutex* lk = new mutex();
};


class MSQueue:public Queue{
	public:
	struct Node{
		Node(int v){val = v;}		
		int val;
		atomic<Node*> next = nullptr;
	};


	struct cnt_ptr{
		cnt_ptr(Node* pointer, int num){
			ptr = pointer;
			cnt = num;
		}
		cnt_ptr(){
			cnt_ptr(nullptr, 0);
		}
		Node* ptr;
		int cnt;
	};
	MSQueue(){
		cout<<"Initializing M&S Queue"<<endl;
		Node* dummy = new Node(-1);
		head = cnt_ptr(dummy,0);
		tail = cnt_ptr(dummy,0); 
	};
	void enqueue(int val){
		cnt_ptr t = cnt_ptr(nullptr, 0);
		Node* e;
		Node* n;
		Node* null = nullptr;
		n = new Node(val);
		while(true){
			t = tail.load(); e = t.ptr->next.load();
			//cant compare with atomic?
			//if( t.ptr == tail.ptr && t.cnt == tail.cnt){
				if(e==nullptr && cas(t.ptr->next,null,n,memory_order_seq_cst)){break;}
				else if(e!=null){cas(tail,t,cnt_ptr(e,t.cnt+1),memory_order_seq_cst);}
			//}
		}
		cas(tail,t,cnt_ptr(n,t.cnt+1),memory_order_seq_cst);
	}

	int dequeue(){
		cnt_ptr t;
		cnt_ptr h;
		Node* n;
		while(true){
			h=head.load(); t=tail.load(); n=h.ptr->next.load();
			//cant compare with atomic?
			//if( memcmp(&h, &head, sizeof(h))){
				if(h.ptr == t.ptr && h.cnt == t.cnt){
					if(n==nullptr){return -1;}
					else{cas(tail,t,cnt_ptr(n,t.cnt+1),memory_order_seq_cst);}
				}
				else{
					int ret=n->val;
					if(cas(head,h,cnt_ptr(n,h.cnt+1),memory_order_seq_cst)){
						//delete h.ptr;
						return ret;
					}
				}
			//}
		}
	}
	private:
	atomic<cnt_ptr> head;
	atomic<cnt_ptr> tail;
	
	
};

//randomly push and pop a sequence from 0 to n*numThreads between threads
void thread_stack(int tid, int n, atomic<int>* poppedVals, Stack* stack){
	int i = n*tid;
	int end = i+n;

	bar->arrive_and_wait();
	if(tid==0){
		clock_gettime(CLOCK_MONOTONIC,&startTime);
	}
	bar->arrive_and_wait();
	
	while(i<end){
		//pick random number, push if 1, pop if 0
		if(rand()&1){
			stack->push(i);
			i++;
		}else{
			int val = stack->pop();
			if(val>=0){
				fai(poppedVals[val],1,memory_order_relaxed);
			}
		}
	}
	int val;
	//once all values are pushed, pop until an empty stack
	do{
		val = stack->pop();
		if(val>=0){
			fai(poppedVals[val],1,memory_order_relaxed);
		}
	}while(val!=-1);
	
	bar->arrive_and_wait();
	if(tid==0){
		clock_gettime(CLOCK_MONOTONIC,&endTime);
	}
	bar->arrive_and_wait();
}

void thread_faststack(int tid, int n, Stack* stack){
	int i = n*tid;
	int end = i+n;

	bar->arrive_and_wait();
	if(tid==0){
		clock_gettime(CLOCK_MONOTONIC,&startTime);
	}
	bar->arrive_and_wait();
	
	while(i<end){
		//pick random number, push if 1, pop if 0
		if(rand()&1){
			stack->push(i);
			i++;
		}else{
			stack->pop();
		}
	}
	int val;
	//once all values are pushed, pop until an empty stack
	do{
		val = stack->pop();
	}while(val!=-1);
	
	bar->arrive_and_wait();
	if(tid==0){
		clock_gettime(CLOCK_MONOTONIC,&endTime);
	}
	bar->arrive_and_wait();
}

//check if each value appears exactly once 
bool retrieved_correctly(atomic<int>* vals, int n){
	/*for(auto val:*vals){cout<<val<<endl;}*/
	
	//does every value occur exactly once
	for(int i = 0; i<n; i++){
		if(vals[i] != 1){
			cout<< "ERROR: Item " << i << " appears " << vals[i] << " times " << endl;
			return false;
		}
	}
	return true;
}

void thread_fastqueue(int tid, int n, Queue* queue){
	int i = n*tid;
	int end = i+n;

	bar->arrive_and_wait();
	if(tid==0){
		clock_gettime(CLOCK_MONOTONIC,&startTime);
	}
	bar->arrive_and_wait();
	
	while(i<end){
		//pick random number, push if 1, pop if 0
		if(rand()&1){
			queue->enqueue(i);
			i++;
		}else{
			queue->dequeue();
		}
	}
	//once all values are pushed, pop until an empty stack
	int val = 0;
	do{
		val = queue->dequeue();
	}while(val!=-1);
		
	bar->arrive_and_wait();
	if(tid==0){
		clock_gettime(CLOCK_MONOTONIC,&endTime);
	}
	bar->arrive_and_wait();
}


void thread_queue(int tid, int n, atomic<int>* dequeuedVals, Queue* queue){
	int i = n*tid;
	int end = i+n;

	bar->arrive_and_wait();
	if(tid==0){
		clock_gettime(CLOCK_MONOTONIC,&startTime);
	}
	bar->arrive_and_wait();
	
	while(i<end){
		//pick random number, push if 1, pop if 0
		if(rand()&1){
			queue->enqueue(i);
			i++;
		}else{
			int val = queue->dequeue();
			if(val>=0){
				fai(dequeuedVals[val],1,memory_order_relaxed);
			}
		}
	}
	int val;
	//once all values are pushed, pop until an empty stack
	do{
		val = queue->dequeue();
		if(val>=0){
			fai(dequeuedVals[val],1,memory_order_relaxed);
		}
	}while(val!=-1);
		
	bar->arrive_and_wait();
	if(tid==0){
		clock_gettime(CLOCK_MONOTONIC,&endTime);
	}
	bar->arrive_and_wait();
}

void thread_pop(int tid, vector<int>* vals, Stack* stack){
	bar->arrive_and_wait();
	if(tid==0){
		clock_gettime(CLOCK_MONOTONIC,&startTime);
	}
	bar->arrive_and_wait();
	int v;
	do{
		v = stack->pop();
		if(v!=-1) vals->push_back(v);
	}while(v != -1);
	bar->arrive_and_wait();
	if(tid==0){
		clock_gettime(CLOCK_MONOTONIC,&endTime);
	}
	bar->arrive_and_wait();
}

void thread_dequeue(int tid, vector<int>* vals, Queue* queue){
	bar->arrive_and_wait();
	if(tid==0){
		clock_gettime(CLOCK_MONOTONIC,&startTime);
	}
	bar->arrive_and_wait();
	int v;
	do{
		v = queue->dequeue();
		if(v!=-1) vals->push_back(v);
	}while(v != -1);
	bar->arrive_and_wait();
	if(tid==0){
		clock_gettime(CLOCK_MONOTONIC,&endTime);
	}
	bar->arrive_and_wait();
}

bool in_descending_order(vector<int>* vals){
	int size = vals->size();
	for(int i = 1; i<size; i++){
		if(!((*vals)[i]<(*vals)[i-1])){
			cout<< "ERROR: " << (*vals)[i] << " comes after " << (*vals)[i-1] << endl;
			return false;
		}
	}
	return true; 
}
bool in_ascending_order(vector<int>* vals){
	int size = vals->size();
	for(int i = 1; i<size; i++){
		if(!((*vals)[i]>(*vals)[i-1])){
			cout<< "ERROR: " << (*vals)[i] << " comes after " << (*vals)[i-1] << endl;
			return false;
		}
	}
	return true; 
}
void thread_push(int tid, Stack* stack, int n){
	int start = tid*n;
	int end = start+n;
	bar->arrive_and_wait();
	if(tid==0){
		clock_gettime(CLOCK_MONOTONIC,&startTime);
	}
	bar->arrive_and_wait();
	for(int i = start; i<end; i++){
		stack->push(i);
	}
	bar->arrive_and_wait();
	if(tid==0){
		clock_gettime(CLOCK_MONOTONIC,&endTime);
	}
	bar->arrive_and_wait();
}

void thread_enqueue(int tid, Queue* queue, int n){
	int start = tid*n;
	int end = start+n;
	bar->arrive_and_wait();
	if(tid==0){
		clock_gettime(CLOCK_MONOTONIC,&startTime);
	}
	bar->arrive_and_wait();
	for(int i = start; i<end; i++){
		queue->enqueue(i);
	}
	bar->arrive_and_wait();
	if(tid==0){
		clock_gettime(CLOCK_MONOTONIC,&endTime);
	}
	bar->arrive_and_wait();
}

bool test_push(int numThreads, Stack* stack, int numItems){
	//launch threads
	vector<thread*> threads;
	threads.resize(numThreads);
	for(int i=1; i<numThreads; i++){
		threads[i] = new thread(thread_push,i,stack,numItems);
	}
	thread_push(0,stack,numItems); // master also calls thread_push

	for(size_t i=1; i<numThreads; i++){
		threads[i]->join();
		delete threads[i];
	}
	
	//check for correctness
	vector<int> vals = vector<int>();
	int v;
	do{
		v = stack->pop();
		if(v!=-1) vals.push_back(v);
	}while(v != -1);

	
	//in descending order per thread
	for(int i = 0; i<numThreads; i++){
		int expected = numItems*(i+1)-1;
		for(int val: vals){
			//if val was pushed by thread i
			if(val>=numItems*i && val<numItems*(i+1)){
				if(val == expected){
					expected -= 1;
				}else{
					return false;
				}
			}
		}
	}
	
	//each value occurs once
	atomic<int>* valCount = new atomic<int>[numItems*numThreads];
	for(int i = 0; i<numItems*numThreads; i++) valCount[i] = 0;
	for(int val : vals){
		valCount[val] += 1;
	}
	
	return retrieved_correctly(valCount, numItems*numThreads); 
}

bool test_enqueue(int numThreads, Queue* queue, int numItems){
	//launch threads
	vector<thread*> threads;
	threads.resize(numThreads);
	for(int i=1; i<numThreads; i++){
		threads[i] = new thread(thread_enqueue,i,queue,numItems);
	}
	thread_enqueue(0,queue,numItems); // master also calls thread_enqueue

	for(size_t i=1; i<numThreads; i++){
		threads[i]->join();
		delete threads[i];
	}
	
	//check for correctness
	vector<int> vals = vector<int>();
	int v;
	do{
		v = queue->dequeue();
		if(v!=-1) vals.push_back(v);
	}while(v != -1);

	
	//in ascending order per thread
	for(int i = 0; i<numThreads; i++){
		int expected = numItems*i;
		for(int val: vals){
			//if val was enqueued by thread i
			if(val>=numItems*i && val<numItems*(i+1)){
				if(val == expected){
					expected += 1;
				}else{
					return false;
				}
			}
		}
	}
	
	//each value occurs once
	atomic<int>* valCount = new atomic<int>[numItems*numThreads];
	for(int i = 0; i<numItems*numThreads; i++) valCount[i] = 0;
	for(int val : vals){
		valCount[val] += 1;
	}
	
	return retrieved_correctly(valCount, numItems*numThreads); 
}

bool test_pop(int numThreads, Stack* stack, int numItems){
	//initialize values
	vector<thread*> threads;
	threads.resize(numThreads);
	for(int i = 0; i<numItems; i++){
		stack->push(i);
	}
	vector<int>** threadVals = new vector<int>* [numThreads];
	for(int i = 0; i<numThreads; i++){
		threadVals[i] = new vector<int>();
	}
	
	//launch threads
	
	for(int i=1; i<numThreads; i++){
		threads[i] = new thread(thread_pop,i,threadVals[i],stack);
	}
	thread_pop(0,threadVals[0],stack); // master also calls thread_pop
	
	
	for(size_t i=1; i<numThreads; i++){
		threads[i]->join();
		delete threads[i];
	}

	
	//check for correctness
		//are values in descending order
	for(int i=1; i<numThreads; i++){
		if(!in_descending_order(threadVals[i])){
			return false;
		}
	}

	atomic<int>* vals = new atomic<int>[numItems];
	for(int i = 0; i<numItems; i++) vals[i] = 0;
	
	for(int i = 0; i<numThreads; i++){
		for(int val : *threadVals[i]){
			vals[val] += 1;
		}
	}
	//does each value appear only once
	return retrieved_correctly(vals, numItems);
	
}

bool test_dequeue(int numThreads, Queue* queue, int numItems){
	//initialize values
	vector<thread*> threads;
	threads.resize(numThreads);
	for(int i = 0; i<numItems; i++){
		queue->enqueue(i);
	}
	vector<int>** threadVals = new vector<int>* [numThreads];
	for(int i = 0; i<numThreads; i++){
		threadVals[i] = new vector<int>();
	}
	
	//launch threads
	
	for(int i=1; i<numThreads; i++){
		threads[i] = new thread(thread_dequeue,i,threadVals[i],queue);
	}
	thread_dequeue(0,threadVals[0],queue); // master also calls thread_pop
	
	
	for(size_t i=1; i<numThreads; i++){
		threads[i]->join();
		delete threads[i];
	}

	
	//check for correctness
		//are values in ascending order
	for(int i=0; i<numThreads; i++){
		if(!in_ascending_order(threadVals[i])) return false;
	}

	//does each value appear only once
	atomic<int>* vals = new atomic<int>[numItems];
	for(int i = 0; i<numItems; i++) vals[i] = 0;
	
	for(int i = 0; i<numThreads; i++){
		for(int val : *threadVals[i]){
			vals[val] += 1;
		}
	}

	return retrieved_correctly(vals, numItems);
}

bool test_stack(int numThreads, Stack* stack, int numItems){
	//initialize values
	vector<thread*> threads;
	threads.resize(numThreads);
	int n = numItems;
	int total = n*numThreads;
	//counts how many times each value occurs (should be one for each)
	atomic<int>* poppedVals = new atomic<int>[total];
	for(int i = 0; i<total; i++){
		poppedVals[i] = 0;
	}
	
	//launch threads
	
	for(int i=1; i<numThreads; i++){
		threads[i] = new thread(thread_stack,i,n,poppedVals,stack);
	}
	thread_stack(0,n,poppedVals,stack); // master also calls thread_stack

	
	for(size_t i=1; i<numThreads; i++){
		threads[i]->join();
		delete threads[i];
	}
	
	return retrieved_correctly(poppedVals, n*numThreads);
}

bool test_faststack(int numThreads, Stack* stack, int numItems){
	//initialize values
	vector<thread*> threads;
	threads.resize(numThreads);
	int n = numItems;
	int total = n*numThreads;
	
	//launch threads
	
	for(int i=1; i<numThreads; i++){
		threads[i] = new thread(thread_faststack,i,n,stack);
	}
	thread_faststack(0,n,stack); // master also calls thread_stack

	
	for(size_t i=1; i<numThreads; i++){
		threads[i]->join();
		delete threads[i];
	}
	
	return true;
}


bool test_queue(int numThreads, Queue* queue, int numItems){
	//initialize values
	vector<thread*> threads;
	threads.resize(numThreads);
	int n = numItems;
	int total = n*numThreads;
	//counts how many times each value occurs (should be one for each)
	atomic<int>* dequeuedVals = new atomic<int>[total];
	for(int i = 0; i<total; i++){
		dequeuedVals[i] = 0;
	}
	
	//launch threads
	
	for(int i=1; i<numThreads; i++){
		threads[i] = new thread(thread_queue,i,n,dequeuedVals,queue);
	}
	thread_queue(0,n,dequeuedVals,queue); // master also calls thread_stack

	
	for(size_t i=1; i<numThreads; i++){
		threads[i]->join();
		delete threads[i];
	}
	
	//checks for correctness
	return retrieved_correctly(dequeuedVals, total);
}

bool test_fastqueue(int numThreads, Queue* queue, int numItems){
	//initialize values
	vector<thread*> threads;
	threads.resize(numThreads);
	int n = numItems;
	int total = n*numThreads;
	
	//launch threads
	
	for(int i=1; i<numThreads; i++){
		threads[i] = new thread(thread_fastqueue,i,n,queue);
	}
	thread_fastqueue(0,n,queue); // master also calls thread_stack

	
	for(size_t i=1; i<numThreads; i++){
		threads[i]->join();
		delete threads[i];
	}
	
	//checks for correctness
	return true;
}

int main(int argc, char* argv[]) {
	//parse flags
	int opt; 
	int option_index = 0;
	int numThreads = 1;
	int numItems = 100;
	string container = "";
	string test = "";
	static struct option long_options[] = {
            {"name",     0, 0,  'p'},
            {"container",  1, 0, 'c'},
            {"test",    1, 0,  'x' },
			{"n",    1, 0,  'n' },
			{"t", 1, 0, 't'},
            {0,         0,                 0,  0 }
        };  

	
	while((opt = getopt_long(argc, argv, "p:c:x:n:t:", long_options,&option_index)) != -1) 
    { 
      switch(opt){
		case 'p':
			cout<<"Peyton Barger"<<endl;
			break;
		case 'c':
			container = optarg;
			break;
		case 'x':
			test = optarg;
			break;
		case 'n':
			numItems = stoi(optarg);
			break;
		case 't':
			numThreads = stoi(optarg);
			break;
	  }
    } 
	
	bar = new barrier(numThreads);
	Stack* stack;
	Queue* queue;
	if(container == "sglstack"){
		stack = new SGLStack();
	}else if(container == "tstack"){
		stack = new TStack();
	}else if(container == "sglqueue"){
		queue = new SGLQueue();
	}else if(container == "msqueue"){
		queue = new MSQueue();
	} else{
		queue = new SGLQueue();
		stack = new SGLStack();
	}
	bool correct = false;
	if(test == "pop"){
		//sequential pushes, concurrent pops
		correct = test_pop(numThreads,stack,numItems);
	}else if(test == "push"){
		//concurrent pushes, tests with sequential pops
		correct = test_push(numThreads,stack,numItems);
	}else if(test == "enqueue"){
		//concurrent queues, sequential dequeues
		correct = test_enqueue(numThreads,queue,numItems);
	}else if(test == "dequeue"){
		//sequential queues, concurrent dequeues
		correct = test_dequeue(numThreads,queue,numItems);
	}else if(test == "stack"){
		//random pops and pushes
		correct = test_stack(numThreads,stack,numItems);
	}else if(test == "queue"){
		//random queues and dequeues
		correct = test_queue(numThreads,queue,numItems);
	}else if(test == "faststack"){
		//same as test_stack except doesn't check for correctness
		correct = test_faststack(numThreads,stack,numItems);
	}else if(test == "fastqueue"){
		//same as test_queue except doesn't check for correctness
		correct = test_fastqueue(numThreads,queue,numItems);
	}
	
	//print time
	unsigned long long elapsed_ns;
	elapsed_ns = (endTime.tv_sec-startTime.tv_sec)*1000000000 + (endTime.tv_nsec-startTime.tv_nsec);
	printf("Elapsed (ns): %llu\n",elapsed_ns);
	double elapsed_s = ((double)elapsed_ns)/1000000000.0;
	printf("Elapsed (s): %lf\n",elapsed_s);
	cout<<"Test Complete"<<endl<<"result: ";
	if(correct)cout<< "PASS" << endl;
	else cout<<"FAIL"<<endl;
}
//sample run ./main --name --container=sglstack --test=stack -n10000 -t4