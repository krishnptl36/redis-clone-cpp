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

std::string handleEcho(const std::string& input){
  int count = 0;
  for(int i=0;i<input.size();++i){
    if(input[i] == '$'){
      count++;
      if(count == 2){
        return input.substr(i);
      }
      else{
        return "";
      }
    } 
  }
  return "";
  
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


  // while(true){
  //   int client_fd = accept(server_fd, (struct sockaddr *) &client_addr, (socklen_t *) &client_addr_len);
  //   if(client_fd < 0){
  //     if (errno == EINTR) continue;
  //     std::perror("accept");
  //     break;
  //   }
  //   std::cout << "Client connected\n";
  //   std::thread([client_fd](){
  //     char buffer[1024];
  //     const char response[] = "+PONG\r\n";
  //     while (recv(client_fd, buffer, sizeof(buffer), 0) > 0) { 
  //           if (send(client_fd, response, sizeof(response) - 1, 0) < 0) {
  //             break;
  //           }
  //       }
  //     close(client_fd);
  //   }).detach();  

  char buffer[1024];
  int client_fd = accept(server_fd, (struct sockaddr *) &client_addr, (socklen_t *) &client_addr_len);
  size_t byteread = recv(client_fd, buffer, sizeof(buffer),0);
  std::string input(buffer,byteread);
  std::string reply = handleEcho(input);
  send(client_fd, reply.data(), reply.size(), 0);

  }



  
