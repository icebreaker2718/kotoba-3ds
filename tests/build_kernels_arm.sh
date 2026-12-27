#!/bin/sh
# The OCR runtime's ARM11 assembly against plain C (tests/test_vocr_kernels.c), built for the 3DS's CPU with a Linux ARM
# cross compiler and run under qemu-arm.
#   apt install gcc-arm-linux-gnueabihf qemu-user
set -e
cd "$(dirname "$0")"
ARCH="-march=armv6k -mtune=mpcore -mfloat-abi=hard -mfpu=vfp -marm -fomit-frame-pointer"
INC="-I../plugin/Includes/vocr"
mkdir -p arm_build
for f in vocr vocr_lines vocr_lines_refine vocr_lines_rows; do
  arm-linux-gnueabihf-gcc $ARCH -O2 -std=gnu99 -ffp-contract=off $INC -c ../plugin/Sources/vocr/$f.c -o arm_build/k_$f.o
done
arm-linux-gnueabihf-gcc $ARCH -static -O2 -std=gnu99 -ffp-contract=off $INC -o test_kernels_arm test_vocr_kernels.c -lm
arm-linux-gnueabihf-gcc $ARCH -static -O2 -std=gnu99 -ffp-contract=off -DKT_SPOTTER $INC -o test_kernels_spot_arm \
  test_vocr_kernels.c arm_build/k_*.o -lm
qemu-arm ./test_kernels_arm
qemu-arm ./test_kernels_spot_arm
