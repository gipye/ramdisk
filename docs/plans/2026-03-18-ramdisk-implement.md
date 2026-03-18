# RAM Block Device Driver Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Linux 커널 6.8용 RAM 블록 디바이스 드라이버(`/dev/ramdisk`)를 blk-mq, sysfs 통계, 모듈 파라미터와 함께 완전 구현한다.

**Architecture:** `ramdisk.c`에서 blk-mq로 I/O 요청을 처리하고 vmalloc된 RAM에 memcpy로 읽기/쓰기를 수행한다. sysfs 통계는 `sysfs.c`로 분리하고 `ramdisk.h`에 공유 구조체를 정의한다. QEMU VM에서 테스트 스크립트로 검증한다.

**Tech Stack:** Linux kernel 6.8, blk-mq API, sysfs, vmalloc, QEMU/KVM, Ubuntu 24.04 cloud image

---

## Task 1: Makefile + 헤더 파일

**Files:**
- Create: `Makefile`
- Create: `src/ramdisk.h`

**Step 1: Makefile 작성**

```makefile
obj-m += ramdisk.o
ramdisk-objs := src/ramdisk.o src/sysfs.o

KDIR := /lib/modules/$(shell uname -r)/build

all:
	$(MAKE) -C $(KDIR) M=$(PWD) modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) clean
```

파일 저장: `Makefile`

**Step 2: 헤더 파일 작성**

```c
/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _RAMDISK_H
#define _RAMDISK_H

#include <linux/blkdev.h>
#include <linux/blk-mq.h>
#include <linux/genhd.h>
#include <linux/atomic.h>
#include <linux/spinlock.h>
#include <linux/vmalloc.h>

#define RAMDISK_NAME     "ramdisk"
#define RAMDISK_MINORS   1
#define SECTOR_SIZE      512

struct ramdisk_dev {
    u8                    *data;
    u64                    size;        /* bytes */
    spinlock_t             lock;
    struct gendisk        *disk;
    struct blk_mq_tag_set  tag_set;

    /* sysfs stats */
    atomic64_t  reads;
    atomic64_t  writes;
    atomic64_t  read_bytes;
    atomic64_t  write_bytes;
};

/* sysfs.c에서 정의, ramdisk.c에서 사용 */
extern const struct attribute_group *ramdisk_attr_groups[];

#endif /* _RAMDISK_H */
```

파일 저장: `src/ramdisk.h`

**Step 3: 빌드 확인 (파일만 있는 상태)**

```bash
ls Makefile src/ramdisk.h
```

Expected: 두 파일 모두 존재

**Step 4: Commit**

```bash
git add Makefile src/ramdisk.h
git commit -m "feat: add Makefile and ramdisk.h header"
```

---

## Task 2: sysfs 통계 구현 (`sysfs.c`)

**Files:**
- Create: `src/sysfs.c`

**Step 1: sysfs.c 작성**

```c
// SPDX-License-Identifier: GPL-2.0
#include <linux/device.h>
#include <linux/sysfs.h>
#include "ramdisk.h"

static struct ramdisk_dev *dev_from_disk(struct gendisk *disk)
{
    return disk->private_data;
}

static ssize_t rd_reads_show(struct device *dev,
                              struct device_attribute *attr, char *buf)
{
    struct ramdisk_dev *rd = dev_from_disk(dev_to_disk(dev));
    return sprintf(buf, "%lld\n", atomic64_read(&rd->reads));
}
static DEVICE_ATTR_RO(rd_reads);

static ssize_t rd_writes_show(struct device *dev,
                               struct device_attribute *attr, char *buf)
{
    struct ramdisk_dev *rd = dev_from_disk(dev_to_disk(dev));
    return sprintf(buf, "%lld\n", atomic64_read(&rd->writes));
}
static DEVICE_ATTR_RO(rd_writes);

static ssize_t rd_read_bytes_show(struct device *dev,
                                   struct device_attribute *attr, char *buf)
{
    struct ramdisk_dev *rd = dev_from_disk(dev_to_disk(dev));
    return sprintf(buf, "%lld\n", atomic64_read(&rd->read_bytes));
}
static DEVICE_ATTR_RO(rd_read_bytes);

static ssize_t rd_write_bytes_show(struct device *dev,
                                    struct device_attribute *attr, char *buf)
{
    struct ramdisk_dev *rd = dev_from_disk(dev_to_disk(dev));
    return sprintf(buf, "%lld\n", atomic64_read(&rd->write_bytes));
}
static DEVICE_ATTR_RO(rd_write_bytes);

static struct attribute *ramdisk_attrs[] = {
    &dev_attr_rd_reads.attr,
    &dev_attr_rd_writes.attr,
    &dev_attr_rd_read_bytes.attr,
    &dev_attr_rd_write_bytes.attr,
    NULL,
};

static const struct attribute_group ramdisk_attr_group = {
    .attrs = ramdisk_attrs,
};

const struct attribute_group *ramdisk_attr_groups[] = {
    &ramdisk_attr_group,
    NULL,
};
```

파일 저장: `src/sysfs.c`

**Step 2: Commit**

```bash
git add src/sysfs.c
git commit -m "feat: add sysfs stats interface"
```

---

## Task 3: 메인 드라이버 구현 (`ramdisk.c`)

**Files:**
- Create: `src/ramdisk.c`

**Step 1: ramdisk.c 작성**

```c
// SPDX-License-Identifier: GPL-2.0
/*
 * ramdisk.c — RAM-backed block device driver
 *
 * /dev/ramdisk 블록 디바이스를 구현한다.
 * blk-mq를 사용해 I/O 요청을 처리하고 vmalloc된 메모리에
 * 데이터를 저장한다.
 */
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/blkdev.h>
#include <linux/blk-mq.h>
#include <linux/vmalloc.h>
#include "ramdisk.h"

static int size_mb = 256;
module_param(size_mb, int, 0444);
MODULE_PARM_DESC(size_mb, "Size of RAM disk in MB (default: 256)");

static struct ramdisk_dev *rd_dev;
static int rd_major;

/* ------------------------------------------------------------------ */
/* I/O 처리                                                              */
/* ------------------------------------------------------------------ */

/*
 * 하나의 bio_vec(연속된 메모리 영역)을 처리한다.
 * bio_vec: 커널이 I/O 요청을 쪼개서 넘겨주는 단위 조각.
 */
static void ramdisk_do_bvec(struct ramdisk_dev *rd, struct page *page,
                             unsigned int len, unsigned int off,
                             blk_opf_t op, sector_t sector)
{
    void *mem;
    u64 disk_off = sector * SECTOR_SIZE; /* 섹터 번호 → 바이트 오프셋 */

    mem = kmap_atomic(page); /* page를 CPU가 접근 가능한 주소로 매핑 */
    if (op_is_write(op)) {
        memcpy(rd->data + disk_off, mem + off, len);
        atomic64_inc(&rd->writes);
        atomic64_add(len, &rd->write_bytes);
    } else {
        memcpy(mem + off, rd->data + disk_off, len);
        atomic64_inc(&rd->reads);
        atomic64_add(len, &rd->read_bytes);
    }
    kunmap_atomic(mem);
}

/*
 * blk-mq 요청 처리 함수 — 커널이 I/O 요청을 가져다 줄 때마다 호출된다.
 * req: 하나의 I/O 요청 (여러 bio_vec의 묶음)
 */
static blk_status_t ramdisk_queue_rq(struct blk_mq_hw_ctx *hctx,
                                      const struct blk_mq_queue_data *bd)
{
    struct request *req = bd->rq;
    struct ramdisk_dev *rd = req->q->queuedata;
    struct bio_vec bvec;
    struct req_iterator iter;
    sector_t sector = blk_rq_pos(req); /* 시작 섹터 번호 */

    blk_mq_start_request(req);

    /* 요청 범위 검사 */
    if (blk_rq_pos(req) + blk_rq_sectors(req) >
        get_capacity(rd->disk)) {
        blk_mq_end_request(req, BLK_STS_IOERR);
        return BLK_STS_IOERR;
    }

    /* req 안의 모든 bio_vec을 순회하며 처리 */
    rq_for_each_segment(bvec, req, iter) {
        ramdisk_do_bvec(rd, bvec.bv_page, bvec.bv_len,
                        bvec.bv_offset, req->cmd_flags, sector);
        sector += bvec.bv_len >> SECTOR_SHIFT;
    }

    blk_mq_end_request(req, BLK_STS_OK);
    return BLK_STS_OK;
}

static const struct blk_mq_ops ramdisk_mq_ops = {
    .queue_rq = ramdisk_queue_rq,
};

/* ------------------------------------------------------------------ */
/* 초기화 / 정리                                                          */
/* ------------------------------------------------------------------ */

static int __init ramdisk_init(void)
{
    struct ramdisk_dev *rd;
    int ret;

    rd = kzalloc(sizeof(*rd), GFP_KERNEL);
    if (!rd)
        return -ENOMEM;

    rd->size = (u64)size_mb * 1024 * 1024;
    spin_lock_init(&rd->lock);

    /* 1. RAM 할당 */
    rd->data = vmalloc(rd->size);
    if (!rd->data) {
        ret = -ENOMEM;
        goto err_data;
    }

    /* 2. blk-mq tag_set 설정 */
    rd->tag_set.ops       = &ramdisk_mq_ops;
    rd->tag_set.nr_hw_queues = 1;
    rd->tag_set.queue_depth  = 128;
    rd->tag_set.numa_node    = NUMA_NO_NODE;
    rd->tag_set.flags        = BLK_MQ_F_SHOULD_MERGE;
    ret = blk_mq_alloc_tag_set(&rd->tag_set);
    if (ret)
        goto err_tag_set;

    /* 3. gendisk 생성 */
    rd->disk = blk_mq_alloc_disk(&rd->tag_set, rd);
    if (IS_ERR(rd->disk)) {
        ret = PTR_ERR(rd->disk);
        goto err_disk;
    }

    /* disk 설정 */
    rd->disk->major       = rd_major;
    rd->disk->first_minor = 0;
    rd->disk->minors      = RAMDISK_MINORS;
    rd->disk->fops        = NULL; /* blk-mq가 처리 */
    rd->disk->private_data = rd;
    rd->disk->flags       |= GENHD_FL_NO_PART;
    snprintf(rd->disk->disk_name, DISK_NAME_LEN, RAMDISK_NAME);
    set_capacity(rd->disk, rd->size >> SECTOR_SHIFT);

    /* sysfs attr groups 등록 */
    rd->disk->groups = ramdisk_attr_groups;

    /* 4. 커널에 블록 디바이스 등록 */
    ret = add_disk(rd->disk);
    if (ret)
        goto err_add_disk;

    rd_dev = rd;
    pr_info("ramdisk: loaded, size=%dMB, major=%d\n",
            size_mb, rd_major);
    return 0;

err_add_disk:
    put_disk(rd->disk);
err_disk:
    blk_mq_free_tag_set(&rd->tag_set);
err_tag_set:
    vfree(rd->data);
err_data:
    kfree(rd);
    return ret;
}

static void __exit ramdisk_exit(void)
{
    if (!rd_dev)
        return;

    del_gendisk(rd_dev->disk);
    put_disk(rd_dev->disk);
    blk_mq_free_tag_set(&rd_dev->tag_set);
    vfree(rd_dev->data);
    kfree(rd_dev);
    rd_dev = NULL;

    pr_info("ramdisk: unloaded\n");
}

module_init(ramdisk_init);
module_exit(ramdisk_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("ramdisk project");
MODULE_DESCRIPTION("RAM-backed block device driver (blk-mq)");
```

파일 저장: `src/ramdisk.c`

**Step 2: Commit**

```bash
git add src/ramdisk.c
git commit -m "feat: implement core blk-mq RAM block device driver"
```

---

## Task 4: 빌드 및 컴파일 오류 수정

**Files:**
- Modify: `src/ramdisk.c` (필요 시)
- Modify: `src/sysfs.c` (필요 시)

**Step 1: 빌드**

```bash
cd /root/ramdisk/.worktrees/feature-implement
make 2>&1 | tee build.log
```

Expected: `ramdisk.ko` 생성. 경고/오류 없음.

**Step 2: 오류 확인**

```bash
grep -E "error:|warning:" build.log | head -30
```

Expected: 출력 없음

**Step 3: .ko 파일 확인**

```bash
ls -lh ramdisk.ko
modinfo ramdisk.ko
```

Expected: `filename`, `license: GPL`, `parm: size_mb` 등 출력

**Step 4: Commit (변경사항 있을 경우)**

```bash
git add -u
git commit -m "fix: resolve build warnings/errors"
```

---

## Task 5: QEMU VM 세팅 (`scripts/setup-qemu.sh`)

**Files:**
- Create: `scripts/setup-qemu.sh`

**Step 1: setup-qemu.sh 작성**

```bash
#!/bin/bash
# QEMU VM 자동 세팅 스크립트
# 이 서버 안에서 테스트용 Ubuntu VM을 띄운다
# 사용법: bash scripts/setup-qemu.sh

set -e

UBUNTU_VERSION="24.04"
CLOUD_IMAGE="ubuntu-${UBUNTU_VERSION}-server-cloudimg-amd64.img"
CLOUD_IMAGE_URL="https://cloud-images.ubuntu.com/releases/${UBUNTU_VERSION}/release/${CLOUD_IMAGE}"
VM_DISK="scripts/vm-disk.qcow2"
VM_SEED="scripts/seed.iso"
SSH_PORT=2222

# 의존성 확인
check_deps() {
    for cmd in qemu-system-x86_64 qemu-img cloud-localds wget; do
        if ! command -v "$cmd" &>/dev/null; then
            echo "ERROR: $cmd 가 없습니다."
            echo "  sudo apt install qemu-kvm cloud-image-utils wget"
            exit 1
        fi
    done
}

# cloud-init 설정 (자동 로그인, SSH 키, 커널 헤더 설치)
create_seed() {
    echo "cloud-init seed 생성 중..."
    cat > /tmp/user-data <<EOF
#cloud-config
password: ramdisk
chpasswd: { expire: False }
ssh_pwauth: True
package_update: true
packages:
  - linux-headers-$(uname -r)
  - kmod
  - e2fsprogs
  - xfsprogs
EOF
    cat > /tmp/meta-data <<EOF
instance-id: ramdisk-vm
local-hostname: ramdisk-vm
EOF
    cloud-localds "$VM_SEED" /tmp/user-data /tmp/meta-data
}

# Ubuntu cloud image 다운로드
download_image() {
    if [ ! -f "scripts/${CLOUD_IMAGE}" ]; then
        echo "Ubuntu ${UBUNTU_VERSION} cloud image 다운로드 중..."
        wget -O "scripts/${CLOUD_IMAGE}" "$CLOUD_IMAGE_URL"
    else
        echo "이미지 이미 있음: scripts/${CLOUD_IMAGE}"
    fi

    if [ ! -f "$VM_DISK" ]; then
        echo "VM 디스크 생성 중 (4GB)..."
        qemu-img create -F qcow2 -b "$(pwd)/scripts/${CLOUD_IMAGE}" \
            -f qcow2 "$VM_DISK" 4G
    fi
}

# VM 실행
start_vm() {
    echo "VM 시작 중 (SSH: localhost:${SSH_PORT})..."
    echo "첫 부팅 시 커널 헤더 설치로 2-3분 걸릴 수 있습니다."
    echo ""
    echo "접속 방법: ssh -p ${SSH_PORT} ubuntu@localhost"
    echo "비밀번호: ramdisk"
    echo ""
    qemu-system-x86_64 \
        -m 512M \
        -smp 2 \
        -enable-kvm \
        -nographic \
        -drive file="$VM_DISK",format=qcow2 \
        -drive file="$VM_SEED",format=raw \
        -net nic \
        -net user,hostfwd=tcp::${SSH_PORT}-:22
}

mkdir -p scripts
check_deps
download_image
create_seed
start_vm
```

파일 저장: `scripts/setup-qemu.sh`

**Step 2: 실행 권한 부여**

```bash
chmod +x scripts/setup-qemu.sh
```

**Step 3: Commit**

```bash
git add scripts/setup-qemu.sh
git commit -m "feat: add QEMU VM setup script"
```

---

## Task 6: 테스트 스크립트 (`test/test_ramdisk.sh`)

**Files:**
- Create: `test/test_ramdisk.sh`

**Step 1: test_ramdisk.sh 작성**

```bash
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
        ((PASS++))
    else
        red "$desc"
        ((FAIL++))
    fi
}

# ── 준비 ──────────────────────────────────────────────────
echo "=== ramdisk 테스트 시작 (size=${SIZE_MB}MB) ==="

[ -f "$KO" ] || { echo "ERROR: $KO 없음. scp로 복사하세요."; exit 1; }
[ "$EUID" -eq 0 ] || { echo "ERROR: root로 실행하세요 (sudo)"; exit 1; }

# 기존 모듈 제거
rmmod ramdisk 2>/dev/null || true
mkdir -p "$MNT"

# ── Test 1: 모듈 로드 ────────────────────────────────────
insmod "$KO" size_mb="$SIZE_MB"
check "모듈 로드" test -b "$DEV"

# ── Test 2: 디바이스 크기 확인 ──────────────────────────
EXPECTED_SECTORS=$(( SIZE_MB * 1024 * 1024 / 512 ))
ACTUAL_SECTORS=$(cat /sys/block/ramdisk/size)
check "디바이스 크기 (${SIZE_MB}MB)" [ "$ACTUAL_SECTORS" -eq "$EXPECTED_SECTORS" ]

# ── Test 3: ext4 포맷 + 마운트 ──────────────────────────
mkfs.ext4 -F "$DEV" &>/dev/null
check "ext4 포맷" mount "$DEV" "$MNT"

# ── Test 4: 파일 쓰기/읽기 ──────────────────────────────
echo "Hello, ramdisk!" > "$MNT/test.txt"
check "파일 쓰기/읽기" grep -q "Hello, ramdisk!" "$MNT/test.txt"

# ── Test 5: 대용량 파일 쓰기 (10MB) ─────────────────────
dd if=/dev/urandom of="$MNT/bigfile" bs=1M count=10 &>/dev/null
check "대용량 파일 쓰기 (10MB)" test -f "$MNT/bigfile"

# ── Test 6: sysfs 통계 확인 ──────────────────────────────
READS=$(cat /sys/block/ramdisk/rd_reads 2>/dev/null || echo 0)
WRITES=$(cat /sys/block/ramdisk/rd_writes 2>/dev/null || echo 0)
check "sysfs reads > 0" [ "$READS" -gt 0 ]
check "sysfs writes > 0" [ "$WRITES" -gt 0 ]

# ── Test 7: umount + rmmod + 재로드 ─────────────────────
umount "$MNT"
rmmod ramdisk
insmod "$KO" size_mb="$SIZE_MB"
check "재로드 후 디바이스 존재" test -b "$DEV"

# ── 정리 ────────────────────────────────────────────────
rmmod ramdisk 2>/dev/null || true
rmdir "$MNT" 2>/dev/null || true

echo ""
echo "=== 결과: PASS=${PASS}, FAIL=${FAIL} ==="
[ "$FAIL" -eq 0 ] && echo "모든 테스트 통과!" || exit 1
```

파일 저장: `test/test_ramdisk.sh`

**Step 2: 실행 권한 부여**

```bash
chmod +x test/test_ramdisk.sh
```

**Step 3: Commit**

```bash
git add test/test_ramdisk.sh
git commit -m "feat: add integration test script"
```

---

## Task 7: QEMU VM에서 통합 테스트

**전제:** `make`가 성공하고 `ramdisk.ko`가 존재해야 한다.

**Step 1: QEMU 의존성 설치 (이 서버에서)**

```bash
sudo apt install -y qemu-kvm cloud-image-utils wget
```

Expected: 오류 없이 설치 완료

**Step 2: VM 시작 (백그라운드 터미널에서)**

```bash
bash scripts/setup-qemu.sh
```

첫 부팅은 2-3분 소요. 로그인 프롬프트가 뜨면 준비 완료.

**Step 3: .ko와 테스트 스크립트 VM으로 전송**

```bash
# VM이 준비되면 (새 터미널에서)
scp -P 2222 ramdisk.ko ubuntu@localhost:/tmp/
scp -P 2222 test/test_ramdisk.sh ubuntu@localhost:/tmp/
```

Expected: 두 파일 전송 성공

**Step 4: VM에서 테스트 실행**

```bash
ssh -p 2222 ubuntu@localhost
# VM 안에서:
sudo bash /tmp/test_ramdisk.sh 64
```

Expected:
```
=== ramdisk 테스트 시작 (size=64MB) ===
[PASS] 모듈 로드
[PASS] 디바이스 크기 (64MB)
[PASS] ext4 포맷
[PASS] 파일 쓰기/읽기
[PASS] 대용량 파일 쓰기 (10MB)
[PASS] sysfs reads > 0
[PASS] sysfs writes > 0
[PASS] 재로드 후 디바이스 존재
=== 결과: PASS=8, FAIL=0 ===
모든 테스트 통과!
```

**Step 5: 모든 테스트 통과 시 Commit**

```bash
# 개발 서버에서
git add -u
git commit -m "test: all integration tests passing on QEMU VM"
```

---

## Task 8: 브랜치 완료

모든 테스트 통과 후 `superpowers:finishing-a-development-branch` 스킬을 사용해 브랜치를 main에 병합한다.
