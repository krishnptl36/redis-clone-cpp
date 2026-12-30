#include <iostream>
#include <cstdlib>
#include <string>
#include <cstring>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <thread>
#include <cerrno>
#include <cstdio>
#include <unordered_map>
#include <mutex>
#include <vector>
#include <chrono>



std::vector<std::string> parseRESP(const std::string& input) {

    // Create an empty vector to store the command and its arguments.
    std::vector<std::string> result;

    // Skip the array header (e.g., *3\r\n).
    // find() returns the index of \r.
    // +2 skips both \r and \n and moves i to the first $.
    size_t i = input.find("\r\n") + 2;

    // Continue until we reach the end of the input string.
    while (i < input.size()) {

        // '$' indicates the beginning of a RESP bulk string.
        if (input[i] == '$') {

          // Find the next \r\n starting from index i.
          // This identifies where the length field ends.
          size_t end = input.find("\r\n", i);

          // Extract the number between '$' and '\r\n'.
          // i + 1 skips the '$' character.
          // end - i - 1 calculates the number of digits.
          // stoi() converts the extracted string into an integer.
          // Example: "$12\r\n" -> "12" -> 12.
          int length = std::stoi(input.substr(i + 1, end - i - 1));

          // Skip \r\n after the length field.
          // Now i points to the beginning of the actual data.
          i = end + 2;

          // Extract 'length' bytes starting from index i.
          // Store the extracted data inside the result vector.
          // Example: result.push_back("SET").
          result.push_back(input.substr(i, length));

          // Skip the extracted data and its trailing \r\n.
          // Move i to the beginning of the next bulk string ($).
          i = i + length + 2;
        }
        else {

            // Stop parsing if the current character is not '$'.
            break;
        }
    }

    // Return the vector containing the command and its arguments.
    return result;
}

std::string handleEcho(const std::string& input){
  int count = 0;
  for(int i=0;i<input.size();++i){
    if(input[i] == '$'){
      count++;
      if(count == 2){
        return input.substr(i);
      }
    } 
  }
  return "";
  
}

auto expiry = std::chrono::steady_clock::now()
              + std::chrono::milliseconds(100);

std::unordered_map<std::string, std::string> database;
std::mutex databaseMutex;

std::unordered_map<
    std::string,
    std::chrono::steady_clock::time_point
> expiryDatabase;

std::string handleGETSET(const std::vector<std::string>& result) {

    std::lock_guard<std::mutex> lock(databaseMutex);

    // Normal SET
    if (result.size() == 3 && result[0] == "SET") {

        database[result[1]] = result[2];

        expiryDatabase.erase(result[1]);

        return "+OK\r\n";
    }

    // SET with expiration
    else if (result.size() == 5 &&
             result[0] == "SET" &&
             (result[3] == "PX" || result[3] == "px")) {

        int milliseconds = std::stoi(result[4]);

        if (milliseconds <= 0) {
            return "-ERR invalid expire time\r\n";
        }

        database[result[1]] = result[2];

        expiryDatabase[result[1]] =
            std::chrono::steady_clock::now() +
            std::chrono::milliseconds(milliseconds);

        return "+OK\r\n";
    }

    // GET
    else if (result.size() == 2 && result[0] == "GET") {

        // Check expiration
        if (expiryDatabase.find(result[1]) != expiryDatabase.end()) {

            if (std::chrono::steady_clock::now() >=
                expiryDatabase[result[1]]) {

                database.erase(result[1]);
                expiryDatabase.erase(result[1]);

                return "$-1\r\n";
            }
        }

        // Retrieve value
        if (database.find(result[1]) != database.end()) {

            std::string value = database[result[1]];

            return "$" + std::to_string(value.size())
                   + "\r\n" + value + "\r\n";
        }

        return "$-1\r\n";
    }

    return "-ERR invalid command or arguments\r\n";
}

std::unordered_map<std::string, std::vector<std::string>> listDatabase;

std::string Handle_RPUSH(const std::vector<std::string>& result) {

    // Protect the shared database from multiple threads.
    std::lock_guard<std::mutex> lock(databaseMutex);

    // RPUSH requires a command, key, and at least one element.
    if (result.size() < 3) {
        return "-ERR wrong number of arguments\r\n";
    }

    // Extract the key from the parsed result.
    std::string key = result[1];

    // Start from index 2 because index 0 is the command
    // and index 1 is the key.
    for (int i = 2; i < result.size(); ++i) {

        // Create a list if the key doesn't exist.
        // Append the element to the end of the list.
        listDatabase[key].push_back(result[i]);
    }

    // Get the total number of elements in the list.
    int count = listDatabase[key].size();

    // Return the count as a RESP integer.
    return ":" + std::to_string(count) + "\r\n";
}

std::string Handle_LRANGE(const std::vector<std::string>& result) {

    std::lock_guard<std::mutex> lock(databaseMutex);

    if (result.size() != 4) {
        return "-ERR wrong number of arguments\r\n";
    }

    std::string key = result[1];

    int start = std::stoi(result[2]);
    int stop = std::stoi(result[3]);

    if (listDatabase.find(key) == listDatabase.end()) {
        return "*0\r\n";
    }

    // Get the actual size dynamically
    int size = listDatabase[key].size();

    // Support negative indices
    if (start < 0) {
        start = size + start;
    }

    if (stop < 0) {
        stop = size + stop;
    }

    if (start < 0) {
        start = 0;
    }

    if (stop >= size) {
        stop = size - 1;
    }

    if (start >= size || start > stop) {
        return "*0\r\n";
    }

    // Calculate the number of requested elements dynamically
    int count = stop - start + 1;

    std::string response = "*" + std::to_string(count) + "\r\n";

    for (int i = start; i <= stop; ++i) {

        std::string value = listDatabase[key][i];

        response += "$" + std::to_string(value.size())
                    + "\r\n" + value + "\r\n";
    }

    return response;
}

std::string Handle_LPUSH(const std::vector<std::string>& result) {

    // Protect the shared database
    std::lock_guard<std::mutex> lock(databaseMutex);

    // Check minimum number of arguments
    if (result.size() < 3) {
        return "-ERR wrong number of arguments\r\n";
    }

    // Extract the key
    std::string key = result[1];

    // Insert every element at the beginning
    for (int i = 2; i < result.size(); ++i) {

        listDatabase[key].insert(
            listDatabase[key].begin(), result[i]
        );
    }

    // Get the total length of the list
    int count = listDatabase[key].size();

    // Return RESP integer
    return ":" + std::to_string(count) + "\r\n";
}

std::string return_len(const std::vector<std::string>& result) {

    std::lock_guard<std::mutex> lock(databaseMutex);

    if (result.size() != 2) {
        return "-ERR wrong number of arguments\r\n";
    }

    std::string key = result[1];

    // Check whether the list exists
    if (listDatabase.find(key) == listDatabase.end()) {
        return ":0\r\n";
    }

    int count = 0;

    for (int i = 0; i < listDatabase[key].size(); ++i) {
        count++;
    }

    return ":" + std::to_string(count) + "\r\n";
}


int main(int argc, char **argv) {
  // Flush after every std::cout / std::cerr
  std::cout << std::unitbuf;
  std::cerr << std::unitbuf;
  
  int server_fd = socket(AF_INET, SOCK_STREAM, 0);
  if (server_fd < 0) {
   std::cerr << "Failed to create server socket\n";
   return 1;
  }
  
  // Since the tester restarts your program quite often, setting SO_REUSEADDR
  // ensures that we don't run into 'Address already in use' errors
  int reuse = 1;
  if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
    std::cerr << "setsockopt failed\n";
    return 1;
  }
  
  struct sockaddr_in server_addr;
  server_addr.sin_family = AF_INET;
  server_addr.sin_addr.s_addr = INADDR_ANY;
  server_addr.sin_port = htons(6379);
  
  if (bind(server_fd, (struct sockaddr *) &server_addr, sizeof(server_addr)) != 0) {
    std::cerr << "Failed to bind to port 6379\n";
    return 1;
  }
  
  int connection_backlog = 5;
  if (listen(server_fd, connection_backlog) != 0) {
    std::cerr << "listen failed\n";
    return 1;
  }
  
  struct sockaddr_in client_addr;
  int client_addr_len = sizeof(client_addr);
  std::cout << "Waiting for a client to connect...\n";

  // You can use print statements as follows for debugging, they'll be visible when running tests.
  std::cout << "Logs from your program will appear here!\n";

  // Uncomment the code below to pass the first stage
  // below line is one client 
  // int client_fd = accept(server_fd, (struct sockaddr *) &client_addr, (socklen_t *) &client_addr_len);
  // std::cout << "Client connected\n";
  // in task we have to Handle Multiple Clients

  


  while(true){
    int client_fd = accept(server_fd, nullptr, nullptr);

    if (client_fd < 0) {
        if (errno == EINTR) continue;
        std::perror("accept");
        break;
    }

    std::cout << "Client connected\n";

    std::thread([client_fd]() {
        char buffer[1024];
        ssize_t byteread;

        while ((byteread = recv(client_fd, buffer,
                                sizeof(buffer), 0)) > 0) {

            std::string input(buffer, byteread);
            std::string reply;

            // Parse the input
            std::vector<std::string> result = parseRESP(input);

            if (result.empty()) {
                continue;
            }

            if (result[0] == "PING") {
                reply = "+PONG\r\n";
            }

            else if (result[0] == "ECHO" && result.size() == 2) {
                reply = handleEcho(input);
            }

            else if (result[0] == "SET" || result[0] == "GET") {
                 reply = handleGETSET(result);
            }

            else if(result[0] == "RPUSH"){
                 reply = Handle_RPUSH(result);
            }
            else if (result[0] == "LRANGE") {
                  reply = Handle_LRANGE(result);
            }
            else if (result[0] == "LPUSH") {
                  reply = Handle_LPUSH(result);
            }
            else if(result[0] == "LLEN"){
                  reply = return_len(result);
            }

            else {
                reply = "-ERR unknown command or arguments\r\n";
            }

            if (send(client_fd, reply.data(), reply.size(), 0) < 0) {
                break;
            }
        }

        close(client_fd);

    }).detach();
  }
close(server_fd);
return 0;
}



  
