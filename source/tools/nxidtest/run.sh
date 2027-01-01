#!/bin/sh
# PC test of the NXDN ID list (needs tools/data/NXDN.csv): sh tools/nxidtest/run.sh
set -e
cd "$(dirname "$0")"
(cd ../.. && objcopy -I binary -O pe-x86-64 -B i386:x86-64 tools/data/nxdnids.bin tools/nxidtest/ids.o)
M=../../src/callloc.cpp; [ -f $M ] || M=
g++ -std=gnu++17 -O1 -w -Istub -o test_ids.exe test_ids.cpp ../../src/dv/nxdn_ids.cpp $M ids.o
./test_ids.exe
