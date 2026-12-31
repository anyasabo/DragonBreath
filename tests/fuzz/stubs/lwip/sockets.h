#pragma once
// Only the SSE task uses recv(). The fuzz harness does not run that task.
// The host sockets give getsockname(), getpeername() and inet_ntop().
#include <arpa/inet.h>   // inet_ntop()
#include <netinet/in.h>
#include <sys/socket.h>
