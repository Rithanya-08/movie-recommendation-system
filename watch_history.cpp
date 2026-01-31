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
#include <queue>

using namespace std;

mutex mtx;  

struct User {
    int id;
    string password;
};

struct Movie {
    string name;
    string genre;
};

unordered_map<string, User> loadUsers(const string& filename) {
    unordered_map<string, User> users;
    ifstream file(filename);
    string line;
    getline(file, line);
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

unordered_map<int, Movie> loadMovies(const string& filename) {
    unordered_map<int, Movie> movies;
    ifstream file(filename);
    string line;
    getline(file, line);
    while (getline(file, line)) {
        istringstream ss(line);
        string id, movie_name, genre;
        getline(ss, id, ',');
        getline(ss, movie_name, ',');
        getline(ss, genre, ',');
        movies[stoi(id)] = {movie_name, genre};
    }
    return movies;
}

unordered_map<int, set<int>> loadWatchHistory(const string& filename) {
    unordered_map<int, set<int>> watch_history;
    ifstream file(filename);
    string line;
    getline(file, line);
    while (getline(file, line)) {
        istringstream ss(line);
        string user_id, movie_id;
        getline(ss, user_id, ',');
        getline(ss, movie_id, ',');
        watch_history[stoi(user_id)].insert(stoi(movie_id));
    }
    return watch_history;
}

double jaccardSimilarity(const set<int>& user1, const set<int>& user2) {
    set<int> intersection, union_set;
    set_intersection(user1.begin(), user1.end(), user2.begin(), user2.end(), inserter(intersection, intersection.begin()));
    set_union(user1.begin(), user1.end(), user2.begin(), user2.end(), inserter(union_set, union_set.begin()));
    return union_set.empty() ? 0.0 : (double)intersection.size() / union_set.size();
}

void mapFunction(int target_user_id, const set<int>& target_watched, 
                 const unordered_map<int, set<int>>& watch_history, 
                 vector<pair<int, double>>& local_similarities, 
                 const vector<int>& user_ids, int start, int end) {
    for (int i = start; i < end; ++i) {
        int user_id = user_ids[i];
        if (user_id == target_user_id) continue;
        double similarity = jaccardSimilarity(target_watched, watch_history.at(user_id));
        if (similarity > 0) { 
            lock_guard<mutex> lock(mtx);
            local_similarities.push_back({user_id, similarity});
        }
    }
}

vector<pair<int, double>> shuffleSortFunction(vector<vector<pair<int, double>>>& thread_similarities) {
    vector<pair<int, double>> all_similarities;
    for (const auto& sim : thread_similarities) {
        all_similarities.insert(all_similarities.end(), sim.begin(), sim.end());
    }
    sort(all_similarities.begin(), all_similarities.end(), [](const pair<int, double>& a, const pair<int, double>& b) {
        return a.second > b.second;
    });
    if (all_similarities.size() > 2) all_similarities.resize(2);
    return all_similarities;
}

vector<int> reduceFunction(const vector<pair<int, double>>& top_users, 
                           const unordered_map<int, set<int>>& watch_history, 
                           const set<int>& target_watched) {
    unordered_map<int, double> movie_scores;
    for (const auto& user_pair : top_users) {
        int user_id = user_pair.first;
        double similarity_score = user_pair.second;
        for (int movie_id : watch_history.at(user_id)) {
            if (target_watched.find(movie_id) == target_watched.end()) {
                movie_scores[movie_id] += similarity_score;
            }
        }
    }
    vector<pair<int, double>> sorted_movies(movie_scores.begin(), movie_scores.end());
    sort(sorted_movies.begin(), sorted_movies.end(), [](const pair<int, double>& a, const pair<int, double>& b) {
        return a.second > b.second;
    });
    vector<int> recommended_movies;
    for (const auto& movie_pair : sorted_movies) {
        recommended_movies.push_back(movie_pair.first);
        if (recommended_movies.size() >= 10) break;
    }
    return recommended_movies;
}

vector<int> recommendMovies(int target_user_id, const unordered_map<int, set<int>>& watch_history, int num_threads) {
    if (!watch_history.count(target_user_id)) return {};
    const set<int>& target_watched = watch_history.at(target_user_id);
    vector<int> user_ids;
    for (const auto& entry : watch_history) {
        user_ids.push_back(entry.first);
    }
    vector<thread> threads;
    vector<vector<pair<int, double>>> thread_similarities(num_threads);
    int chunk_size = user_ids.size() / num_threads;
    for (int i = 0; i < num_threads; ++i) {
        int start = i * chunk_size;
        int end = (i == num_threads - 1) ? user_ids.size() : start + chunk_size;
        threads.emplace_back(mapFunction, target_user_id, ref(target_watched), ref(watch_history), 
                             ref(thread_similarities[i]), user_ids, start, end);
    }
    for (auto& t : threads) t.join();
    vector<pair<int, double>> top_users = shuffleSortFunction(thread_similarities);
    return reduceFunction(top_users, watch_history, target_watched);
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
    if (users.find(username) == users.end() || users[username].password != password) {
        cout << "Invalid username or password. Exiting..." << endl;
        return 0;
    }
    int user_id = users[username].id;
    int num_threads = thread::hardware_concurrency();  
    vector<int> recommendations = recommendMovies(user_id, watch_history, num_threads);
    if (!recommendations.empty()) {
        cout << "Recommended Movies:" << endl;
        for (int movie_id : recommendations) {
            cout << "- " << movies[movie_id].name << endl;
        }
    } else {
        cout << "No recommendations available." << endl;
    }
    return 0;
}






