#include "rshell.c"

int transfer_command(int argc, char **argv)
{
    return str_eq(argv[0], "recv") ? cmd_recv(argc, argv) : cmd_push(argc, argv);
}
