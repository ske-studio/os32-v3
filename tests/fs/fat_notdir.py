"""Check FAT path error translation at the VFS boundary."""
from fs_rename_replace import main, run_probe

if __name__ == "__main__":
    main(lambda config: None, lambda config: run_probe("-DCHECK_NOTDIR"))
