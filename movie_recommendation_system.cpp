#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <mutex>
#include <algorithm>
#include <queue>
#include <random>
#include <condition_variable>
#include <functional>
#include <unordered_map>
#include <unordered_set>
using namespace std;

mutex mtx;
mutex shuffle_mtx;
condition_variable cv;

// User structure
struct User {
    int id;
    string password;
};

// Movie structure
struct Movie {
    string name;
    string genre;
    double rating;
};

// Load user data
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
// Load movie data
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

// Load watch history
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

//Top Rated Movies

// Parse CSV row
vector<string> parse_csv_line(const string &line) {
    vector<string> result;
    stringstream ss(line);
    string cell;
    bool inside_quotes = false;
    string temp;

    while (getline(ss, cell, ',')) {
        if (!inside_quotes && cell.front() == '"') {
            inside_quotes = true;
            temp = cell;
        } else if (inside_quotes) {
            temp += "," + cell;
            if (cell.back() == '"') {
                inside_quotes = false;
                result.push_back(temp.substr(1, temp.size() - 2));
            }
        } else {
            result.push_back(cell);
        }
    }

    return result;
}

// MAP FUNCTION: Extract movie_id and ratings (Each thread runs this separately)
unordered_map<int, vector<double>> map_function(const vector<string> &lines) {
    unordered_map<int, vector<double>> local_ratings_map;

    for (const string &line : lines) {
        vector<string> fields = parse_csv_line(line);
        if (fields.size() < 7) continue;

        try {
            int movie_id = stoi(fields[0]);
            string rating_str = fields[5];

            if (rating_str == "NULL" || rating_str.empty()) continue;
            double rating = stod(rating_str);

            local_ratings_map[movie_id].push_back(rating);
        } catch (...) {
            continue;
        }
    }

    return local_ratings_map;
}

// SHUFFLE PHASE: Merge all partial maps into one
unordered_map<int, vector<double>> shuffle_phase(vector<unordered_map<int, vector<double>>> &partial_maps) {
    unordered_map<int, vector<double>> final_ratings_map;

    for (const auto &partial_map : partial_maps) {
        for (const auto &entry : partial_map) {
            final_ratings_map[entry.first].insert(final_ratings_map[entry.first].end(),
                                                  entry.second.begin(), entry.second.end());
        }
    }
    return final_ratings_map;
}

// REDUCE FUNCTION: Compute average rating
unordered_map<int, pair<string, double>> reduce_function(const unordered_map<int, vector<double>> &ratings_map, unordered_map<int, string> &movie_names) {
    unordered_map<int, pair<string, double>> avg_ratings;

    for (const auto &entry : ratings_map) {
        int movie_id = entry.first;
        vector<double> ratings = entry.second;

        double sum = 0;
        for (double r : ratings) sum += r;

        double avg_rating = ratings.empty() ? 0 : sum / ratings.size();
        avg_ratings[movie_id] = {movie_names[movie_id], avg_rating};
    }
    return avg_ratings;
}

// Load movies and distribute lines among threads
unordered_map<int, string> load_movies(const string &filename, vector<string> &lines) {
    ifstream file(filename);
    unordered_map<int, string> movie_names;
    string line;
    if (!file) {
        cerr << "Error: Could not open " << filename << endl;
        exit(1);
    }

    getline(file, line); // Skip header

    while (getline(file, line)) {
        lines.push_back(line);
    }
    file.close();

    // Extract movie names
    for (const string &line : lines) {
        vector<string> fields = parse_csv_line(line);
        if (fields.size() < 7) continue;

        try {
            int movie_id = stoi(fields[0]);
            string movie_name = fields[1];
            movie_names[movie_id] = movie_name;
        } catch (...) {
            continue;
        }
    }
    return movie_names;
}

// Sort function
bool compare(pair<int, pair<string, double>> a, pair<int, pair<string, double>> b) {
    return a.second.second > b.second.second;
}

// Display top 10
void get_top_10(unordered_map<int, pair<string, double>> &avg_ratings) {
    vector<pair<int, pair<string, double>>> sorted_movies(avg_ratings.begin(), avg_ratings.end());
    sort(sorted_movies.begin(), sorted_movies.end(), compare);

    cout << endl;
    cout << "TOP RATED MOVIES:\n"<<endl;
    for (int i = 0; i < 10 && i < sorted_movies.size(); i++) {
        cout << "- "<< sorted_movies[i].second.first << " (" << sorted_movies[i].second.second << ")"<< "\n";
    }
}

//Watch history recommendation

// Convert movie data for compatibility
unordered_map<int, string> convertMovies(const unordered_map<int, Movie>& movies) {
    unordered_map<int, string> movie_names;
    for (const auto& [id, movie] : movies) {
        movie_names[id] = movie.name;
    }
    return movie_names;
}

// Calculate Jaccard similarity
double jaccardSimilarity(const set<int>& user1, const set<int>& user2) {
    set<int> intersection, union_set;
    set_intersection(user1.begin(), user1.end(), user2.begin(), user2.end(), inserter(intersection, intersection.begin()));
    set_union(user1.begin(), user1.end(), user2.begin(), user2.end(), inserter(union_set, union_set.begin()));
    return union_set.empty() ? 0.0 : (double)intersection.size() / union_set.size();
}

// Recommendation function
vector<pair<int, double>> all_similarities(int target_user_id, const unordered_map<int, set<int>>& watch_history, int num_threads) {
    if (!watch_history.count(target_user_id)) return {};

    const set<int>& target_watched = watch_history.at(target_user_id);
    vector<int> user_ids;
    for (const auto& entry : watch_history) {
        user_ids.push_back(entry.first);
    }

    vector<pair<int, double>> all_similarities;

    for (int user_id : user_ids) {
        if (user_id == target_user_id) continue;
        double similarity = jaccardSimilarity(target_watched, watch_history.at(user_id));
        if (similarity > 0) {
            all_similarities.push_back({user_id, similarity});
        }
    }

    sort(all_similarities.begin(), all_similarities.end(), [](const pair<int, double>& a, const pair<int, double>& b) {
        return a.second > b.second;
    });

    if (all_similarities.size() > 2) all_similarities.resize(2); // Keep top 2 most similar users
    return all_similarities;
}

// REDUCE FUNCTION (Generate Recommendations)
vector<int> reduceFunction(const vector<pair<int, double>>& top_users,
                           const unordered_map<int, set<int>>& watch_history,
                           const set<int>& target_watched) {

    map<int, double> movie_scores;
    for (const auto& user_pair : top_users) {
        int user_id = user_pair.first;
        double similarity_score = user_pair.second;

        for (int movie_id : watch_history.at(user_id)) {
            if (target_watched.find(movie_id) == target_watched.end()) {
                movie_scores[movie_id] += similarity_score; // Weighted score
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

// RECOMMENDATION FUNCTION (Full Parallel MapReduce Pipeline)
vector<int> history(int target_user_id, const unordered_map<int, set<int>>& watch_history, int num_threads) {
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
        threads.emplace_back([&, start, end, i]() {
            for (int j = start; j < end; ++j) {
                int user_id = user_ids[j];
                if (user_id == target_user_id) continue;
                double similarity = jaccardSimilarity(target_watched, watch_history.at(user_id));
                if (similarity > 0) {
                    thread_similarities[i].push_back({user_id, similarity});
                }
            }
        });
    }

    for (auto& t : threads) t.join();

    vector<pair<int, double>> top_users;
    for (const auto& similarities : thread_similarities) {
        top_users.insert(top_users.end(), similarities.begin(), similarities.end());
    }

    sort(top_users.begin(), top_users.end(), [](const pair<int, double>& a, const pair<int, double>& b) {
        return a.second > b.second;
    });

    if (top_users.size() > 2) top_users.resize(2); // Keep top 2 most similar users

    return reduceFunction(top_users, watch_history, target_watched);
}

//surprise recommendations

class ThreadPool {
public:
    explicit ThreadPool(size_t num_threads) : stop(false) {
        for (size_t i = 0; i < num_threads; i++) {
            workers.emplace_back([this] {
                while (true) {
                    function<void()> task;
                    {
                        unique_lock<mutex> lock(this->queue_mutex);
                        this->condition.wait(lock, [this] { return this->stop || !this->tasks.empty(); });
                        if (this->stop && this->tasks.empty()) return;
                        task = std::move(this->tasks.front());
                        this->tasks.pop();
                    }
                    task();
                }
            });
        }
    }

    ~ThreadPool() {
        {
            unique_lock<mutex> lock(queue_mutex);
            stop = true;
        }
        condition.notify_all();
        for (thread &worker : workers) worker.join();
    }

    void enqueue(function<void()> task) {
        {
            unique_lock<mutex> lock(queue_mutex);
            tasks.push(std::move(task));
        }
        condition.notify_one();
    }

private:
    vector<thread> workers;
    queue<function<void()>> tasks;
    mutex queue_mutex;
    condition_variable condition;
    bool stop;
};

//  MAP PHASE 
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

//  SHUFFLE PHASE
void shuffleMappedData(const vector<int>& mapped_data, vector<int>& shuffled_data) {
    lock_guard<mutex> lock(shuffle_mtx);
    shuffled_data = mapped_data;
}

// REDUCE PHASE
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

//  FULL MAPREDUCE FUNCTION
void surprise(int user_id, const unordered_map<int, set<int>>& watch_history,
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
    cout<< endl;
    if (!recommendations.empty()) {
        cout << "EXPLORE THE UNEXPLORED!:\n" << endl;
        for (int movie_id : recommendations) {
            cout << "- " << movies.at(movie_id) << endl;
        }
    } else {
        cout << "No unwatched movies available for recommendation." << endl;
    }
}

// Function to Find Most Watched Genre
vector<pair<int, string>> watch_history;
unordered_map<int, double> movie_ratings;
unordered_map<int, tuple<string, string, double>> movieGenres; // {genre, name, rating}


vector<vector<string>> readCSV(const string& filename, char delimiter = ',') {
    vector<vector<string>> data;
    ifstream file(filename);

    if (!file) {
        cerr << "Error: Unable to open file " << filename << endl;
        return data;
    }

    string line;
    if (getline(file, line)) {} 

    while (getline(file, line)) {
        vector<string> row;
        stringstream ss(line);
        string cell;
        bool insideQuotes = false;
        string temp;

        for (size_t i = 0; i < line.length(); i++) {
            char ch = line[i];

            if (ch == '"') {
                insideQuotes = !insideQuotes; 
            } 
            else if (ch == delimiter && !insideQuotes) {
                row.push_back(temp);
                temp.clear();
            } 
            else {
                temp += ch;
            }
        }

        row.push_back(temp); 

        if (row.size() != 4) {
            cerr << "Error: Invalid data in " << filename << " at line " << data.size() + 2 << " -> " << line << endl;
            continue;
        }

        data.push_back(row);
    }

    file.close();
    return data;
}

void processMovieChunk(vector<vector<string>> &movieData, int start, int end) {
    for (int i = start; i < end; i++) {
        if (movieData[i].size() >= 3) {
            try {
                int movieId = stoi(movieData[i][0]);
                string name = movieData[i][1];
                string genre = movieData[i][2];  
                double rating = (movieData[i][3].empty() || movieData[i][3] == "NULL") ? 0.0 : stod(movieData[i][3]);  

                lock_guard<mutex> lock(mtx);
                movieGenres[movieId] = {genre, name, rating}; // Store genre, name, and rating
            } catch (...) {
                cerr << "Error: Invalid data in movie.csv" << endl;
            }
        }
    }
}

void processWatchChunk(vector<vector<string>> &watchData, int userId, int start, int end) {
    for (int i = start; i < end; i++) {
        auto& row = watchData[i];
        if (row.size() >= 4) { 
            try {
                int watchedUserId = stoi(row[0]);
                int movieId = stoi(row[1]);
                string movieName = row[2]; 
                double rating = (row[3].empty() || row[3] == "NULL") ? 0.0 : stod(row[3]); 

                if (watchedUserId == userId) {
                    lock_guard<mutex> lock(mtx);
                    watch_history.push_back({movieId, movieName});
                    movie_ratings[movieId] = rating;
                }
            } catch (exception &e) {
                cerr << "Error: Invalid data in watch_history.csv at line " << i + 1 << " -> ";
                for (const auto &val : row) cout << val << " | ";
                cout << endl;
            }
        }
    }
}

void fetchWatchHistory(int userId) {
    vector<vector<string>> watchData = readCSV("watch_history.csv", ',');
    vector<vector<string>> movieData = readCSV("movie.csv", ',');

    watch_history.clear();
    movie_ratings.clear();
    movieGenres.clear();

    int numThreads = 4;
    vector<thread> threads;
    int chunkSize = movieData.size() / numThreads;

    for (int i = 0; i < numThreads; i++) {
        int start = i * chunkSize;
        int end = (i == numThreads - 1) ? movieData.size() : start + chunkSize;
        threads.emplace_back(processMovieChunk, ref(movieData), start, end);
    }
    for (auto &t : threads) t.join();

    chunkSize = watchData.size() / numThreads;
    threads.clear();
    for (int i = 0; i < numThreads; i++) {
        int start = i * chunkSize;
        int end = (i == numThreads - 1) ? watchData.size() : start + chunkSize;
        threads.emplace_back(processWatchChunk, ref(watchData), userId, start, end);
    }
    for (auto &t : threads) t.join();
}

void mapGenresChunk(map<string, int> &genreCount, int start, int end) {
    for (int i = start; i < end; i++) {
        int movieId = watch_history[i].first;
        string genre = get<0>(movieGenres[movieId]); // Fetch genre from movieGenres
        lock_guard<mutex> lock(mtx);
        genreCount[genre]++;
    }
}

vector<pair<string, double>> recommendMovies(
    const string& most_watched_genre,
    const unordered_map<int, tuple<string, string, double>>& movies,
    const set<int>& watched_movies
) {
    vector<pair<double, string>> genre_movies; // Store (rating, movie_name)

    for (const auto& movie : movies) {
        int movie_id = movie.first;
        string genre = get<0>(movie.second);
        string name = get<1>(movie.second);
        double rating = get<2>(movie.second);

        if (genre == most_watched_genre && watched_movies.find(movie_id) == watched_movies.end()) {
            genre_movies.push_back({rating, name});
        }
    }

    sort(genre_movies.rbegin(), genre_movies.rend()); // Sort by rating descending

    vector<pair<string, double>> recommendations;
    for (const auto& movie : genre_movies) {
        recommendations.push_back({movie.second, movie.first});
        if (recommendations.size() >= 10) break; // Return top 5 recommendations
    }

    return recommendations;
}

string runMapReduce() {
    map<string, int> genreCount;
    int numThreads = 4;
    vector<thread> threads;
    int chunkSize = watch_history.size() / numThreads;

    for (int i = 0; i < numThreads; i++) {
        int start = i * chunkSize;
        int end = (i == numThreads - 1) ? watch_history.size() : start + chunkSize;
        threads.emplace_back(mapGenresChunk, ref(genreCount), start, end);
    }
    for (auto &t : threads) t.join();

    pair<string, int> mostWatched = {"", 0};
    for (auto& entry : genreCount) {
        if (entry.second > mostWatched.second) {
            mostWatched = entry;
        }
    }
    return mostWatched.first;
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
    vector<string> lines;
    unordered_map<int, string> movie_names = load_movies("movies.csv", lines);

    int num_threads = 4;
    vector<thread> threads;
    vector<unordered_map<int, vector<double>>> partial_maps;
    size_t chunk_size = lines.size() / num_threads;

    for (int i = 0; i < num_threads; i++) {
        size_t start = i * chunk_size;
        size_t end = (i == num_threads - 1) ? lines.size() : (i + 1) * chunk_size;

        vector<string> chunk(lines.begin() + start, lines.begin() + end);
        partial_maps.push_back(map_function(chunk));
    }

    unordered_map<int, vector<double>> ratings_map = shuffle_phase(partial_maps);
    unordered_map<int, pair<string, double>> avg_ratings = reduce_function(ratings_map, movie_names);

    get_top_10(avg_ratings);


    int user_id = users[username].id;
    int num_thread = thread::hardware_concurrency();
    vector<int> recommendations = history(user_id, watch_history, num_thread);

    cout << endl;
    if (!recommendations.empty()) {
        cout << "RECOMMENDATIONS BASED ON WATCH HISTORY:\n" << endl;
        for (int movie_id : recommendations) {
            cout << "- " << movies[movie_id].name << endl;
        }
    } else {
        cout << "No recommendations available." << endl;
    }

    fetchWatchHistory(user_id);
    
    const std::string mostWatchedGenre = runMapReduce();

    std::string var = mostWatchedGenre;

    std::transform(var.begin(), var.end(), var.begin(), ::toupper);

    cout << endl;
    if (!mostWatchedGenre.empty()) {
        std::cout << "TOP RATED MOVIES OF YOUR FAVOURITE GENRE " << var << "\n" << std::endl;
        
        set<int> watched_movies;
        for (auto& entry : watch_history) {
            watched_movies.insert(entry.first);
        }

        vector<pair<string, double>> recommendations = recommendMovies(mostWatchedGenre, movieGenres, watched_movies);

        if (!recommendations.empty()) {
            for (const auto& movie : recommendations) {
                cout << "- "<< movie.first << endl;
            }
        } else {
            cout << "No unwatched movies found in this genre!" << endl;
        }
    } else {
        cout << "No watch history available!" << endl;
    }

    surprise(user_id, watch_history, convertMovies(movies));

    return 0;
}

//g++ -std=c++17 movie_recommendation_system.cpp -o movie -pthread
