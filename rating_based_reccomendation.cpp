#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <thread>
#include <mutex>

using namespace std;

mutex mtx;

// Hardcoded user credentials
unordered_map<string, string> user_credentials = {
    {"john_doe", "John@123"},
    {"alice_smith", "Alice@456"},
    {"bob_jones", "Bob@789"}
};

// Login function
bool login() {
    string username, password;
    cout << "Enter Username: ";
    cin >> username;
    cout << "Enter Password: ";
    cin >> password;

    if (user_credentials.count(username) && user_credentials[username] == password) {
        cout << "Login Successful! Fetching recommendations...\n\n";
        return true;
    } else {
        cout << "Invalid username or password! Exiting...\n";
        return false;
    }
}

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

// **MAP FUNCTION**: Extract movie_id and ratings (Each thread runs this separately)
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

// **SHUFFLE PHASE**: Merge all partial maps into one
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

// **REDUCE FUNCTION**: Compute average rating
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

    cout << "Top 10 Highest Rated Movies:\n";
    for (int i = 0; i < 10 && i < sorted_movies.size(); i++) {
        cout << i + 1 << ". " << sorted_movies[i].second.first << " - Avg Rating: " << sorted_movies[i].second.second << "\n";
    }
}

int main() {
    string movies_file = "movies.csv";
    if (!login()) return 0;

    vector<string> lines;
    unordered_map<int, string> movie_names = load_movies(movies_file, lines);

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
    return 0;
}