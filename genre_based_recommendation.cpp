#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <map>
#include <set>
#include <algorithm>
#include <thread>
#include <mutex>
#include <unordered_map>

using namespace std;

vector<pair<int, string>> watch_history;
unordered_map<int, double> movie_ratings;
unordered_map<int, tuple<string, string, double>> movieGenres; // {genre, name, rating}
mutex mtx;

vector<vector<string>> readCSV(const string& filename, char delimiter = ',') {
    vector<vector<string>> data;
    ifstream file(filename);

    if (!file) {
        cerr << "Error: Unable to open file " << filename << endl;
        return data;
    }

    string line;
    if (getline(file, line)) {} // Skip header

    while (getline(file, line)) {
        vector<string> row;
        stringstream ss(line);
        string cell;
        bool insideQuotes = false;
        string temp;

        for (size_t i = 0; i < line.length(); i++) {
            char ch = line[i];

            if (ch == '"') {
                insideQuotes = !insideQuotes; // Toggle quote state
            } 
            else if (ch == delimiter && !insideQuotes) {
                row.push_back(temp);
                temp.clear();
            } 
            else {
                temp += ch;
            }
        }

        row.push_back(temp); // Last column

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
        if (recommendations.size() >= 5) break; // Return top 5 recommendations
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
    int userId = 1;
    fetchWatchHistory(userId);
    
    string mostWatchedGenre = runMapReduce();
    
    if (!mostWatchedGenre.empty()) {
        cout << "Most watched genre: " << mostWatchedGenre << endl;
        
        set<int> watched_movies;
        for (auto& entry : watch_history) {
            watched_movies.insert(entry.first);
        }

        vector<pair<string, double>> recommendations = recommendMovies(mostWatchedGenre, movieGenres, watched_movies);

        if (!recommendations.empty()) {
            cout << "Recommended movies based on your most-watched genre:\n";
            for (const auto& movie : recommendations) {
                cout << movie.first << endl;
            }
        } else {
            cout << "No unwatched movies found in this genre!" << endl;
        }
    } else {
        cout << "No watch history available!" << endl;
    }

    return 0;
}

