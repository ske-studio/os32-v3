// minigzip selects decompression by the exact basename, without .bin.
// Link with --wrap=main so gzip and gunzip share the same upstream object.
extern int __real_main(int argc, char **argv);

int __wrap_main(int argc, char **argv)
{
    argv[0] = "gunzip";
    return __real_main(argc, argv);
}
