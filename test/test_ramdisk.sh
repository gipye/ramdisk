#!/bin/bash
# VM 안에서 실행하는 ramdisk 통합 테스트
# 사용법: sudo bash test/test_ramdisk.sh [size_mb]
# 예시:   sudo bash test/test_ramdisk.sh 64

set -e

SIZE_MB=${1:-256}
DEV="/dev/ramdisk"
MNT="/mnt/ramdisk_test"
KO="/tmp/ramdisk.ko"
PASS=0
FAIL=0

red()   { echo -e "\033[31m[FAIL]\033[0m $*"; }
green() { echo -e "\033[32m[PASS]\033[0m $*"; }

check() {
    local desc="$1"; shift
    if "$@" &>/dev/null; then
        green "$desc"
        PASS=$((PASS + 1))
    else
        red "$desc"
        FAIL=$((FAIL + 1))
    fi
}

echo "=== ramdisk 테스트 시작 (size=${SIZE_MB}MB) ==="

[ -f "$KO" ] || { echo "ERROR: $KO 없음. scp로 복사하세요."; exit 1; }
[ "$EUID" -eq 0 ] || { echo "ERROR: root로 실행하세요 (sudo)"; exit 1; }

rmmod ramdisk 2>/dev/null || true
mkdir -p "$MNT"

# Test 1: 모듈 로드
insmod "$KO" size_mb="$SIZE_MB"
check "모듈 로드" test -b "$DEV"

# Test 2: 디바이스 크기 확인
EXPECTED_SECTORS=$(( SIZE_MB * 1024 * 1024 / 512 ))
ACTUAL_SECTORS=$(cat /sys/block/ramdisk/size)
check "디바이스 크기 (${SIZE_MB}MB)" [ "$ACTUAL_SECTORS" -eq "$EXPECTED_SECTORS" ]

# Test 3: ext4 포맷 + 마운트
mkfs.ext4 -F "$DEV" &>/dev/null
check "ext4 포맷" mount "$DEV" "$MNT"

# Test 4: 파일 쓰기/읽기
echo "Hello, ramdisk!" > "$MNT/test.txt"
check "파일 쓰기/읽기" grep -q "Hello, ramdisk!" "$MNT/test.txt"

# Test 5: 대용량 파일 쓰기 (10MB)
dd if=/dev/urandom of="$MNT/bigfile" bs=1M count=10 &>/dev/null
check "대용량 파일 쓰기 (10MB)" test -f "$MNT/bigfile"

# Test 6: sysfs 통계 확인
READS=$(cat /sys/block/ramdisk/rd_reads 2>/dev/null || echo 0)
WRITES=$(cat /sys/block/ramdisk/rd_writes 2>/dev/null || echo 0)
check "sysfs reads > 0" [ "$READS" -gt 0 ]
check "sysfs writes > 0" [ "$WRITES" -gt 0 ]

# Test 7: umount + rmmod + 재로드
umount "$MNT"
rmmod ramdisk
insmod "$KO" size_mb="$SIZE_MB"
check "재로드 후 디바이스 존재" test -b "$DEV"

# 정리
rmmod ramdisk 2>/dev/null || true
rmdir "$MNT" 2>/dev/null || true

echo ""
echo "=== 결과: PASS=${PASS}, FAIL=${FAIL} ==="
[ "$FAIL" -eq 0 ] && echo "모든 테스트 통과!" || exit 1
