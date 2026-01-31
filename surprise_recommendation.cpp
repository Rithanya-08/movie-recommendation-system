#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <unordered_map>
#include <set>
#include <string>
#include <thread>
#include <mutex>
#include <algorithm>
#include <random>
#include <queue>
#include <condition_variable>

using namespace std;

mutex mtx;
mutex shuffle_mtx;
condition_variable cv;

// ====== LOADING CSV FILES ======

// Load user data from CSV
unordered_map<string, pair<int, string>> loadUsers(const string& filename) {
    unordered_map<string, pair<int, string>> users;
    ifstream file(filename);
    string line;
    getline(file, line); // Skip header
    while (getline(file, line)) {
        istringstream ss(line);
        string user_id, username, password;
        getline(ss, user_id, ',');
        getline(ss, username, ',');
        getline(ss, password, ',');
        users[username] = {stoi(user_id), password};
    }
    return users;
}

// Load movie data (movie_id -> movie_name)
unordered_map<int, string> loadMovies(const string& filename) {
    unordered_map<int, string> movies;
    ifstream file(filename);
    string line;
    getline(file, line); // Skip header
    while (getline(file, line)) {
        istringstream ss(line);
        string id, movie_name;
        getline(ss, id, ',');
        getline(ss, movie_name, ',');
        movies[stoi(id)] = movie_name;
    }
    return movies;
}

// Load watch history
unordered_map<int, set<int>> loadWatchHistory(const string& filename) {
    unordered_map<int, set<int>> watch_history;
    ifstream file(filename);
    string line;
    getline(file, line); // Skip header
    while (getline(file, line)) {
        istringstream ss(line);
        string user_id, movie_id;
        getline(ss, user_id, ',');
        getline(ss, movie_id, ',');
        watch_history[stoi(user_id)].insert(stoi(movie_id));
    }
    return watch_history;
}

// ====== THREAD POOL ======
class ThreadPool {
public:
    explicit ThreadPool(size_t num_threads);
    ~ThreadPool();
    void enqueue(function<void()> task);

private:
    vector<thread> workers;
    queue<function<void()>> tasks;
    mutex queue_mutex;
    condition_variable condition;
    bool stop;
};

ThreadPool::ThreadPool(size_t num_threads) : stop(false) {
    for (size_t i = 0; i < num_threads; i++) {
        workers.emplace_back([this] {
            while (true) {
                function<void()> task;
                {
                    unique_lock<mutex> lock(this->queue_mutex);
                    this->condition.wait(lock, [this] { return this->stop || !this->tasks.empty(); });
                    if (this->stop && this->tasks.empty()) return;
                    task = std::move(this->tasks.front()); // Explicit std::move
                    this->tasks.pop();
                }
                task();
            }
        });
    }
}

ThreadPool::~ThreadPool() {
    {
        unique_lock<mutex> lock(queue_mutex);
        stop = true;
    }
    condition.notify_all();
    for (thread &worker : workers) worker.join();
}

void ThreadPool::enqueue(function<void()> task) {
    {
        unique_lock<mutex> lock(queue_mutex);
        tasks.push(std::move(task)); // Explicit std::move
    }
    condition.notify_one();
}

// ====== MAP PHASE ======
// Multi-threaded function to map (user_id, unwatched_movie_id) pairs.
void mapUnwatchedMovies(int user_id, const unordered_map<int, string>& movies,
                        const set<int>& watched_movies, vector<int>& mapped_data,
                        int start, int end, vector<int>& all_movie_ids) {
    vector<int> local_mapped_data;
    for (int i = start; i < end; ++i) {
        int movie_id = all_movie_ids[i];
        if (watched_movies.find(movie_id) == watched_movies.end()) {
            local_mapped_data.push_back(movie_id);
        }
    }
    lock_guard<mutex> lock(mtx);
    mapped_data.insert(mapped_data.end(), local_mapped_data.begin(), local_mapped_data.end());
}

// ====== SHUFFLE PHASE ======
// Parallel shuffle function
void shuffleMappedData(const vector<int>& mapped_data, vector<int>& shuffled_data) {
    lock_guard<mutex> lock(shuffle_mtx);
    shuffled_data = mapped_data;
}

// ====== REDUCE PHASE ======
// Multi-threaded function to select recommendations.
void reduceRecommendMovies(const vector<int>& unwatched_movies, set<int>& recommendations, int num_recommendations) {
    if (unwatched_movies.empty()) return;

    random_device rd;
    mt19937 gen(rd());
    vector<int> shuffled = unwatched_movies;
    shuffle(shuffled.begin(), shuffled.end(), gen);

    int count = min(num_recommendations, (int)shuffled.size());
    for (int i = 0; i < count; ++i) {
        recommendations.insert(shuffled[i]);
    }
}

// ====== FULL MAPREDUCE FUNCTION ======
void recommendMovies(int user_id, const unordered_map<int, set<int>>& watch_history,
                     const unordered_map<int, string>& movies, int num_threads = 4) {
    if (!watch_history.count(user_id)) {
        cout << "No watch history found. Cannot generate recommendations." << endl;
        return;
    }

    ThreadPool pool(num_threads);
    vector<int> mapped_data;
    vector<int> all_movie_ids;

    for (const auto& movie : movies) {
        all_movie_ids.push_back(movie.first);
    }

    int chunk_size = movies.size() / num_threads;

    // Parallel Map Phase
    for (int i = 0; i < num_threads; i++) {
        int start = i * chunk_size;
        int end = (i == num_threads - 1) ? movies.size() : (i + 1) * chunk_size;
        pool.enqueue([user_id, &movies, &watch_history, &mapped_data, start, end, &all_movie_ids] {
            mapUnwatchedMovies(user_id, movies, watch_history.at(user_id), mapped_data, start, end, all_movie_ids);
        });
    }

    this_thread::sleep_for(chrono::milliseconds(100)); // Allow threads to complete

    // Shuffle Phase (Parallelized)
    vector<int> shuffled_data;
    pool.enqueue([&] { shuffleMappedData(mapped_data, shuffled_data); });

    this_thread::sleep_for(chrono::milliseconds(100)); // Allow threads to complete

    // Parallel Reduce Phase
    set<int> recommendations;
    pool.enqueue([&] { reduceRecommendMovies(shuffled_data, recommendations, 10); });

    this_thread::sleep_for(chrono::milliseconds(100)); // Allow threads to complete

    // Display Recommendations
    if (!recommendations.empty()) {
        cout << "Recommended Movies:" << endl;
        for (int movie_id : recommendations) {
            cout << "- " << movies.at(movie_id) << endl;
        }
    } else {
        cout << "No unwatched movies available for recommendation." << endl;
    }
}

int main() {
    auto users = loadUsers("users.csv");
    auto movies = loadMovies("movies.csv");
    auto watch_history = loadWatchHistory("watch_history.csv");

    string username, password;
    cout << "Enter Username: ";
    cin >> username;
    cout << "Enter Password: ";
    cin >> password;

    if (users.find(username) == users.end() || users[username].second != password) {
        cout << "Invalid username or password. Exiting..." << endl;
        return 0;
    }
    recommendMovies(users[username].first, watch_history, movies);
    return 0;
}


