# Gzips one file for embedding in the firmware (build step, see CMakeLists.txt).
# mtime=0 keeps the output identical between builds.
import gzip
import sys

source, target = sys.argv[1], sys.argv[2]
with open(source, "rb") as f:
    data = f.read()
with open(target, "wb") as f:
    f.write(gzip.compress(data, compresslevel=9, mtime=0))
