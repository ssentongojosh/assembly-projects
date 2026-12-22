.global _start

.intel_syntax noprefix
# You must know that on x86_64 architecture, return values are passed in the rax register
# The first six function arguments are passed in the registers rdi, rsi, rdx, r10, r8 and r9 in that order
# These are lables <any word>: which act as human readable placeholders for memory addresses. They can be used to define constants
# and also code reuse just like functions in high  level languages
# No direct memeory to memory mov is allowed therefore this fails: mov [rax], [rbx]
# You must use a temporary register to store the value such as mov rcx, [rbx] mov [rax], rcx
#
# word = 2 bytes
# long = 4 bytes
#
# directives begin with a dot such as .zero. They are not instructions. They simply direct teh assembler on how 
# to organize our data in memeory in preparation for communication
# for example .zero 8 tells the compiler to reserve 8 bytes and zero them out

_start:
    call sleep

    xor rsi,rsi

    xor rdx, rdx

    lea rsi, [rip + welcome_message]

    mov rdx, OFFSET message_length

    call write

    call sleep

    xor rsi, rsi

    xor rdx, rdx

    lea rsi, [rip + create_socket]

    mov rdx, OFFSET socket_message

    call write

    call sleep

    # Create socket
    # int socket(int domain, int type, int protocol) returns a file descriptor of the new socket
    # if successful, socket is created and exists in AF but has no address assigned to it
    # A socket is an abstraction (interface) provided by the OS to support multiple communication 
    # technologies with a few reusable system exposed API functions like socket, receive, sendfile and close
    # A socket can be thought of as an endpoint for communication between applications that the OS returns to 
    # the application.
    # The OS just simply return a socket file endpoint that you use to send and receive information between two process
    # over the network, over Bluetooth or on the same machine through the kernel.
    # As the programmer, you dont have to handle the low-level addressing and networking operations 
    # but rather all you do is tell the OS the address family (domain) your desired endpoint belongs to and the
    # OS handles the rest for you. for example, if you wish to write a client application that communicates with a server
    # ,all you do is specify the address family as AF_INET or AF_INET6 for IPV4/IPV6 communication. When you later
    # call sendfile() the OS handles , routing, ARP or NDP (basically the entire network stack operations) on your behalf.
    # If it was communication that was to happen between two process on the same machine, then you would specify
    # the domain as AF_UNIX and the OS would manage kernel local communication for you. if it is communication between a laptop 
    # and a speaker, then you would set the domain to AF_BLUETOOTH and the OS would manage the 
    # Bluetooth stack, device discovery, link establishment and radio transmission for you when you .
    # You can therefore think of the domain (address family) as a communication family that informs the OS of the 
    # addressing and communication mechanisms a particular socket supports. 
    # The socket type specifies the behaviour of the communication channel. For example,one socket type is SOCK_STREAM which
    # dictates that the data transferred is sent as a continous stream of ordered bytes but with no guarantee of the 
    # the borders of the data preserved and with assured delivery of all data guaranteed.The protocol specifies the rules the communicating
    # endpoints must follow such as how to establish the communication, how to terminate it, how to format the data sent,how 
    # to detect errros how to handle lost data and so on. If the protocol is set to zero, the OS looks at teh first two parameters
    # and selects the appropriate protocol. But I advice to be explicit of the protocol you want putting it in in_addr_t
    # that the protocol must align with the behaviour of the socket type and the communication family. For example
    # the protocol for socket type SOCK_STREAM is TCP. TCP specifies that the connection is established through a TCP 3 handshake
    # and bytes are numbered with sequence numbers to ensure the receiving endpoint can put them back in their rigth order 
    # and ensures that more data is sent only when receipient of ealier data has been acknowledged. If any data is lost long
    # the way, TCP ensures that it is retransmitted. 

    mov rdi, 2               # domain = AF_INET (ipv4 internet protocols)

    mov rsi, 1               # type = SOCK_STREAM (TCP - two way and reliable) type defines the communication semantics

    mov rdx, 0               # protocol = IPPROTO_IP

    mov rax, 41              # socket syscall number

    syscall                  # request OS to execute operation on our behalf and put result in rax register

    mov r15, rax  

    call check_error

# preparing to call setsockopt passing it the SOCKREUSEADDR param such that the port address is available for reuse 
# when the server restarts 
# setsockopt(socket, level , option_name, *opt_value, opt_len)
    mov rdi, r15
    mov rsi, 1 
    mov rdx, 2 
    lea r10, [rip + opt_value]
    mov r8, OFFSET opt_value_len
    mov rax, 54
    syscall
    # store listening socket File Descriptor for use when calling listen (because rax is often used and 
# we dont want to risk having our socket endpoint (file descriptor over written) 

    xor rsi,rsi

    xor rdx,rdx

    lea rsi, [rip + bind_to_socket]

    mov rdx, OFFSET bind_message

    call write 

    call sleep
    # Bind socket to IP address and port 
    # int bind(int sockfd, const struct sockaddr *addr, socklen_t addrlen)

    mov rdi, r15             # remember we copied rax (which contained the sockfd created and returned by the OS) into r15 so sockfd = socket(...) whatever socket returned

    lea rsi, [rip + sockaddr_struct] # this is a relative address resolution returning address of the sockaddr_struct

    mov rdx, OFFSET  socklen_t       # socklen_t = socklen_t which 16 calculated via .equ directive

    mov rax, 49              # bind syscall

    syscall

    call check_error


    lea rsi, [rip + listening_on_socket]

    mov rdx, OFFSET listen_message

    call write 

    call sleep 
    # Start listening 

    mov rax, 50              # listen syscall

    mov rdi, r15

    mov rsi, 128

    syscall

    call check_error
# calling sigaction to explicitly ignore child processes that exit and become zombies. By setting the handler of the 
# signal SIGCHLD to ignore, the child's  process table  entry is immediately cleared by the kernel without parent calling 
# having to call wait or waitpid. This prevents zombie processes from piling up which when they become considerably many 
# use up all available processes table entries which teh operating system uses to track processes states. Processes that dont
# have a process entry in this table can not be tracked by the OS and hence cannto be assigned CPU time making the 
# entire system to fail when creating new processes
    mov rax, 13 
    mov rdi, 17 
    lea rsi, [rip + sigaction]
    mov rdx, 0 
    mov r10, 8 
    syscall


    jmp accept_loop

check_error:
    cmp rax, 0 
    jl exit 
    ret

exit:
    lea rsi, [rip + exit_message]
    mov rdx, OFFSET exit_msg_len 
    call write
    mov rdi, -1 
    mov rax, 60
    syscall

sleep:
    
    #sleep 
    #nanosleep(struct timespec *rqtp, struct, struct timespec *rmtp)
    lea rdi, [rip + requested_time]

    xor rsi,rsi

    mov rax, 35

    syscall

    ret

accept_loop:

    # Accept new client connection
# accept(socket, sockaddr, socklen)
    mov rax, 43              # accept syscall

    mov rdi, r15             # pass socket as first argument 

    xor rsi, rsi             # set sockaddr to NULL . We could set this to a pointer to a memory address in bss so that the kernel 
# could write the ip and port of the connected client for us to read and either log or ip rate limit but that is too much 
# for a simple server

    xor rdx, rdx            # set socklen to null 

    syscall                  # the accept syscall is blocking and therefore the process halts here until a connection is made to it. 

    mov r14, rax            # store client socket FD returned by OS into r14

    cmp r14, 0 

    jl accept_loop          # if accept returns negative value, then error occured, jump back to loop 
    # Fork to handle client concurrently

    mov rax, 57              # fork syscall

    syscall


    cmp rax, 0              # if zero, then a child process was successfuly created. there are two processes at this point. 
  # a cild and a parent. two contexts. The kernel must therefore return to both. So teh kernel sets the rax of the child to zero and the rax value
  # of the parent to the process id of its created child. this is how the parent can be able to talk with its child through signaling syscalls like 
  #  kill, wait. if the child process is unsuccessfuly created , then the parent rax return value is negative. And you must knwo that after this syscall
  #  returns , the two processes continue together on teh next instruction 

    je child_process     
    jl close_socket

    jmp parent_process

close_socket:
   mov rdi, r14 
   mov rax, 3 
   syscall

   jmp accept_loop

parent_process:

    # Parent closes client socket and continues accepting

    mov rdi, r14

    mov rax, 3               # close syscall

    syscall

    jmp accept_loop


child_process:

    # Child closes parents listening socket

    mov rax, 3               # close syscall

    mov rdi, r15

    syscall


    # Read HTTP request from client

    mov rdi, r14

    lea rsi, [rip + http_request]

    mov rdx, OFFSET http_req_len 

    mov rax, 0               # read syscall

    syscall

    mov r9, rax              # save bytes read


    # Determine request type
    mov eax, 0x20544547     # this hex value for "GET " in little endian order

    cmp  [rip + http_request], eax 

    je get_request

    mov eax, 0x54534f50     # this is hex value for "POST" in little endian order

    cmp  [rip + http_request], eax

    je post_request

    jmp handle_bad_request

get_request:

    # Extract filename from GET request

    mov rax, 4               # skip "GET "

    mov r11, rax

    jmp check_leading_slash

post_request:
    mov rax, 5               # index of the '/' after "POST "
    mov r11, rax             # 5 = POST

check_leading_slash:
    lea rdx, [rip + http_request]
    cmp byte ptr [rdx + rax], '/'
    jne handle_bad_request   # a request path must start with '/'
    inc rax                  # skip that single '/'

    xor rdi, rdi            # this will act as or counter for writing the request to the file buffer 
# and also for keeping track of how many bytes of the request path we have written. (maximum is 23 as permissions
# the size of file buffer)

    jmp extract_filename



extract_filename:

    lea rbx, [rip + file ]           # memory address pointing to file buffer that will hold request path

    lea rdx, [rip + http_request]   # memory address of buffer in which http request was written by read syscall 

    cmp byte ptr [rdx + rax], ' '   # check for space

    je filename_extracted

    cmp byte ptr [rdx + rax], 0  # check for null terminator 

    je filename_extracted

    cmp byte ptr [rdx + rax], '\r'  # check for carriage return 

    je filename_extracted 

    cmp byte ptr [rdx + rax], '/'

    je reject 

    cmp rdi, 23                     # check whether buffer size has been fully written to l 

    je handle_url_too_long          

    mov r10b, [rdx + rax]            # copy character from http request buffer to file path buffer through a byte register

    mov [rbx + rdi], r10b

    inc rax

    inc rdi

    jmp extract_filename              # continue copying until one check passes 

handle_url_too_long:
    lea rsi, [rip + url_too_long]
    mov rdx, OFFSET req_len 
    call write
    jmp exit_child

filename_extracted:
    mov byte ptr [rbx +  rdi], 0

    cmp rdi, 0 

    je handle_get 

    cmp byte ptr [rbx], '.'

    je reject 

    cmp r11, 4               # check if GbET request

    je handle_get

    cmp r11, 5               # check if POST request

    je handle_post

handle_get:

    # Open file for reading
    cmp rdi, 0 

    je send_index_file

    lea rdi, [rip + file]

open_file:

    mov rsi, 0               # O_RDONLY

    mov rdx, 0

    mov rax, 2               # open syscall

    syscall

    mov r12, rax

    cmp r12, 0 

    jl not_found 



    # Send HTTP response header

    mov rdi, r14

    lea rsi, [rip + get_ok_header]

    mov rdx, OFFSET get_ok_header_len

    mov rax, 1               # write syscall

    syscall



    # calling fstat 
    #
    mov rdi, r12

    lea rsi, [rip + stat]

    mov rax, 5 

    syscall

    mov r15, [rip + stat+48]

    xor r13, r13

    jmp sendfile_loop
 
 send_index_file:
     lea rdi, [rip + index_file]

     jmp open_file

    # Send file content
    # sendfile(out_fd, in_fd, offset, count)
sendfile_loop:
    mov rdi, r14

    mov rsi, r12 

    xor rdx, rdx 

    mov r10, r15

    mov rax, 40        # write syscall

    syscall

    add r13, rax

    cmp r15, r13 

    je close_file

    jmp sendfile_loop


    # Close file
close_file:
    mov rdi, r12

    mov rax, 3               # close syscall

    syscall

    # Close client connection

    mov rdi, r14

    mov rax, 3               # close syscall

    syscall

    jmp exit_child

not_found:
    lea rsi, [rip + response_404]

    mov rdx, OFFSET response_404_len

    call write

    jmp exit_child

handle_path_traversal:
    cmp byte ptr [rdi + 1], '.'
    je reject

reject:
    lea rsi, [rip + path_traversal_detected]

    mov rdx,OFFSET req_len

    call write

    jmp exit_child

handle_post:

    # Open file for writing

    lea rdi, [rip + file]

    mov rsi, 0x241                    # O_WRONLY | O_CREAT | O_TRUNC 

    mov rdx, 0x1A4                   # file permissions 644 (rwx-rwx-rwx) 432-432-432 (owner-group-others)
# owner can read and execute, group and others can only read without execution power 

    mov rax, 2                       # open syscall

    syscall

    mov r12, rax

    cmp r12, 0 

    jl handle_post_issue

    # Find end of HTTP headers (\r\n\r\n)

    xor rcx, rcx

    lea rdx, [rip + http_request]

    jmp find_headers_end

handle_bad_request:
    lea rsi, [rip+bad_request]
    mov rdx, OFFSET response_404_len
    call write 
    jmp exit_child

handle_post_issue:
    lea rsi, [rip + path_traversal_detected]

    mov rdx, OFFSET response_404_len 

    call write

    jmp exit_child 

find_headers_end:

    mov al, [rdx + rcx]

    cmp al, 0

    je headers_not_found


    # Check for \r\n\r\n sequence

    cmp al, 0x0d

    jne next_header_char


    mov al, [rdx + rcx + 1]

    cmp al, 0x0a

    jne next_header_char


    mov al, [rdx + rcx + 2]

    cmp al, 0x0d

    jne next_header_char


    mov al, [rdx + rcx + 3]

    cmp al, 0x0a

    je headers_found


next_header_char:

    inc rcx

    jmp find_headers_end


headers_found:

    add rcx, 4                       # skip past \r\n\r\n

    mov rax, r9

    sub r9, rcx                      # calculate content length

    mov r8, rcx

    jmp write_content


headers_not_found:

    # Treat entire request as content

    mov r8, 0

    jmp write_content


write_content:

    mov rdi, r12

    lea rsi, [rip + http_request]

    add rsi, r8                      # skip headers

    mov rdx, r9                      # content length

    mov rax, 1                       # write syscall

    syscall


    # Close file

    mov rdi, r12

    mov rax, 3                       # close syscall

    syscall


    # Send response

    mov rdi, r14

    lea rsi, [rip + http_response]

    mov rdx, OFFSET http_response_len

    mov rax, 1                       # write syscall

    syscall


    jmp exit_child


exit_child:

    mov rdi, 0

    mov rax, 60                      # exit syscall

    syscall

write:
    # write to terminal 
    # write(uint file_descriptor, char* buffer, size_t count)

    mov rdi, r14

    mov rax, 1 

    syscall

    ret



.section .bss


http_method:
    .skip 4 
.equ http_method_len, .-http_method
http_request:

    .skip 8192
.equ http_req_len, .-http_request

content:

    .skip 256


file:

    .skip 24
stat:
    .skip 144 

.section .data

index_file:
    .asciz "index.html"
get_ok_header:
    .ascii "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\n\r\n"
.equ get_ok_header_len, . - get_ok_header

http_response:

    .ascii "HTTP/1.1 200 OK\r\nContent-Length: 48\r\nContent-Type: application/problem+json\r\nConnection: close\r\n\r\n{\"status\":200, \"Details\":\"Operation Successful\"}"
.equ http_response_len, .-http_response
bad_request:
    .ascii "HTTP/1.1 400 Bad Request\r\nContent-Type: application/problem+json\r\nContent-Length: 60 \r\nConnection: close\r\n\r\n{\"status\":400, \"details\": \"Only GET or POST is allowed\"}"
url_too_long:
    .ascii "HTTP/1.1 400 Bad Request\r\nContent-Type: application/problem+json\r\nContent-Length: 60 \r\nConnection: close\r\n\r\n{\"status\":400, \"details\": \"URI too long. Try again....\"}"
path_traversal_detected:
    .ascii "HTTP/1.1 403 Forbidden\r\nContent-Type: application/problem+json\r\nContent-Length: 60 \r\nConnection: close\r\n\r\n{\"status\":403, \"details\": \"Are you trying to hack us????\"}"
.equ req_len, .-path_traversal_detected
response_404:
    .ascii "HTTP/1.1 404 Not Found\r\nContent-Type: application/problem+json\r\nContent-Length: 60 \r\nConnection: close\r\n\r\n{\"status\":404, \"details\": \"That file does not exist......\"}"
.equ response_404_len, .-response_404

# Data structures
#
# struct sockaddr  {
# sa_family_t sa_family;
# char        sa_data[14];
# }

sockaddr_struct:
    .word 2                          # sin_family =  AF_INET (ipv4)

    .word 0x901F                     # sin_port =  8080 (big endian/ network byte order)

    .long 0                          # sin_addr = INADDR_ANY (which is (in_addr_t) 0x00000000 ) or simply 0.0.0.0

    .zero 8                          # sin_zero = 0  # zero padding to keep the struct 16 bytes
.equ socklen_t, . - sockaddr_struct  # calculate length of this sockaddr structure

welcome_message:
    .string "*** Starting Http Server ***\n\n"

.equ message_length, . - welcome_message
create_socket:
    .string "*** Creating Socket .... ***\n"
.equ socket_message, . - create_socket
bind_to_socket:
    .string "*** Binding to created Socket .... ***\n"
.equ bind_message, . - bind_to_socket
listening_on_socket:
    .string "*** listening on port 8080 ***\n\n"
.equ listen_message, . - listening_on_socket
exit_message:
    .string "Error occured ....\n\n"
.equ exit_msg_len, . - exit_message
requested_time:
    .quad 0
    .quad 0500000000

opt_value:
    .long 1
.equ opt_value_len, . - opt_value

sigaction:
    .quad 1
    .quad 0 
    .long 0 
    .long 0 
    .quad 0 
