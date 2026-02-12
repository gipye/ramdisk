# RAM Block Device Driver

Linux 커널의 Block I/O 서브시스템을 학습하기 위한 완전한 기능을 갖춘 RAM 기반 블록 디바이스 드라이버입니다.

## 개요

이 프로젝트는 표준 파일시스템(ext4, xfs 등)으로 포맷하고 물리 디스크처럼 마운트할 수 있는 `/dev/ramdisk` 블록 디바이스를 구현합니다. 단순한 문자 디바이스와 달리, 이 드라이버는 Page Cache, blk-mq (Block Multi-Queue), I/O 스케줄러를 포함한 완전한 Linux 커널 Block Layer와 통합됩니다.

**이런 분들에게 적합합니다**:
- Linux 커널 내부 구조를 이해하고 싶은 분
- 블록 디바이스 드라이버 개발을 배우고 싶은 분
- 유저 공간에서 하드웨어까지의 I/O 경로를 공부하고 싶은 분
- 커널/시스템 엔지니어링 면접을 준비하는 분

## 주요 기능

- ✅ **실제 블록 디바이스**: 물리 디스크처럼 동작하는 `/dev/ramdisk` 생성
- ✅ **완전한 파일시스템 지원**: `mkfs.ext4`, `mkfs.xfs` 등으로 포맷하고 정상적으로 마운트 가능
- ✅ **blk-mq 통합**: 멀티코어 효율성을 위한 최신 Block Multi-Queue 아키텍처 사용
- ✅ **성능 모니터링**: sysfs를 통한 내장 I/O 통계
- ✅ **크기 설정 가능**: 모듈 로드 시 RAM 디스크 크기 지정
- ✅ **프로덕션 수준의 코드**: 적절한 에러 처리, 락킹, 정리 작업

## 빠른 시작

### 사전 요구사항
```bash
# 커널 헤더 설치
sudo apt-get install linux-headers-$(uname -r)  # Ubuntu/Debian
sudo yum install kernel-devel-$(uname -r)       # RHEL/CentOS
```

### 빌드 및 로드
```bash
# 클론 및 빌드
cd ramdisk/
make

# 모듈 로드 (256MB RAM 디스크)
sudo insmod ramdisk.ko size_mb=256

# 디바이스 생성 확인
lsblk | grep ramdisk
```

### 사용 예제
```bash
# ext4로 포맷
sudo mkfs.ext4 /dev/ramdisk

# 마운트
sudo mkdir -p /mnt/ramdisk
sudo mount /dev/ramdisk /mnt/ramdisk

# I/O 테스트
echo "Hello, RAM Disk!" > /mnt/ramdisk/test.txt
cat /mnt/ramdisk/test.txt

# 정리
sudo umount /mnt/ramdisk
sudo rmmod ramdisk
```

## 아키텍처

### I/O 경로 개요

이 프로젝트의 핵심은 **유저 공간에서 커널 메모리까지의 완전한 I/O 경로**를 이해하는 것입니다:

```
User Application (write/read)
        ↓
   System Call
        ↓
    VFS Layer
        ↓
  Page Cache
        ↓
  Block Layer (submit_bio)
        ↓
    Request Queue
        ↓
  Block Multi-Queue (blk-mq)
        ↓
  Your Driver (queue_rq)
        ↓
   RAM Buffer (vmalloc)
```

### 주요 구조체

- **bio**: Block I/O 요청의 기본 단위
- **request**: 하나 이상의 bio를 포함하는 요청
- **gendisk**: 블록 디바이스 표현
- **request_queue**: I/O 요청을 관리하는 큐

## 프로젝트 구조

```
ramdisk/
├── ramdisk.c           # 메인 드라이버 구현
├── ramdisk.h           # 헤더 파일
├── Makefile            # 빌드 스크립트
├── README.md           # 이 문서
├── DESIGN.md           # 상세 설계 문서
├── test.sh             # 자동 테스트 스크립트
└── Documentation/      # 추가 문서
    ├── io-path.md      # I/O 경로 상세 설명
    ├── blk-mq.md       # Block Multi-Queue 설명
    └── debugging.md    # 디버깅 가이드
```

## 개발 및 테스트

### 소스에서 빌드
```bash
make                    # 모듈 빌드
make clean              # 빌드 산출물 정리
```

### 모듈 파라미터
```bash
sudo insmod ramdisk.ko size_mb=512    # 512MB RAM 디스크 생성
sudo insmod ramdisk.ko size_mb=1024   # 1GB RAM 디스크 생성
```

### 디버깅
```bash
# 커널 로그 실시간 모니터링
dmesg -w

# 모듈 정보 확인
modinfo ramdisk.ko

# I/O 통계 보기
cat /sys/block/ramdisk/stat
```

## 학습 가이드

이 프로젝트는 Linux 커널 블록 디바이스 개발을 통한 학습 여정으로 구성되어 있습니다. 각 단계는 이전 단계를 기반으로 합니다.

### 학습 목표

1. **블록 디바이스와 문자 디바이스의 차이 이해**
2. **완전한 I/O 경로 마스터**: `write()` 시스템 콜에서 물리 저장소까지
3. **blk-mq 아키텍처 학습**: 최신 멀티큐 블록 레이어
4. **Page Cache 상호작용 탐구**: 쓰기가 I/O 요청이 되는 과정
5. **커널 프로그래밍 실습**: 동기화, 메모리 관리, 디버깅

## 단계별 학습 경로

### Step 1: 커널 모듈 기초

**목표**: 커널 프로그래밍에 익숙해지기

#### 학습 내용
- Block device vs Character device 차이
- 커널 모듈 작성 방법 (`module_init`, `module_exit`)
- 동기화 primitives (spinlock, mutex)
- 커널 메모리 관리 (kmalloc, vmalloc)

#### 실습
```bash
# 간단한 커널 모듈 작성 및 로드
sudo insmod hello.ko
dmesg | tail
sudo rmmod hello
```

#### 체크포인트
- [ ] 커널 모듈 로드/언로드 가능
- [ ] `printk`로 커널 로그 출력 확인
- [ ] spinlock을 사용한 간단한 동기화 구현

---

### Step 2: Block Device 등록

**목표**: 최소 동작하는 RAM 블록 디바이스 만들기

#### 구현 사항
1. `register_blkdev()` - 블록 디바이스 등록
2. `gendisk` 구조체 생성 및 초기화
3. `request_queue` 생성 (blk-mq 사용)
4. RAM 버퍼 할당 (`vmalloc`)
5. 기본 read/write 처리

#### 핵심 코드 구조
```c
static blk_status_t ramdisk_queue_rq(struct blk_mq_hw_ctx *hctx,
                                      const struct blk_mq_queue_data *bd)
{
    struct request *rq = bd->rq;
    struct bio_vec bvec;
    struct req_iterator iter;

    blk_mq_start_request(rq);

    rq_for_each_segment(bvec, rq, iter) {
        // RAM 버퍼 ↔ bio data 복사
        void *buf = page_address(bvec.bv_page) + bvec.bv_offset;
        sector_t sector = blk_rq_pos(rq);

        if (rq_data_dir(rq) == WRITE)
            memcpy(ram_buffer + sector * 512, buf, bvec.bv_len);
        else
            memcpy(buf, ram_buffer + sector * 512, bvec.bv_len);
    }

    blk_mq_end_request(rq, BLK_STS_OK);
    return BLK_STS_OK;
}
```

#### 완료 조건
```bash
sudo insmod ramdisk.ko
lsblk | grep ramdisk          # /dev/ramdisk 확인
sudo mkfs.ext4 /dev/ramdisk   # 포맷 성공
sudo mount /dev/ramdisk /mnt  # 마운트 성공
echo "test" > /mnt/test.txt   # 파일 쓰기
cat /mnt/test.txt             # 파일 읽기
```

#### 체크포인트
- [ ] `/dev/ramdisk` 디바이스 노드 생성
- [ ] `mkfs.ext4` 성공
- [ ] 마운트 및 파일 읽기/쓰기 성공

---

### Step 3: 깊이 있는 이해

**목표**: "돌아간다" → "왜 이렇게 동작하는지 설명 가능"

#### 학습 포인트

##### 1. Bio → Request 변환 과정
- `submit_bio()`가 어떻게 호출되는가?
- Block layer가 bio를 어떻게 request로 병합하는가?
- Elevator (I/O scheduler) 역할

##### 2. Block Multi-Queue (blk-mq) 아키텍처
- Single queue vs Multi queue
- Hardware queue vs Software queue
- `blk_mq_ops` 구조체의 각 콜백 함수 역할

##### 3. Page Cache와의 관계
- Write: Dirty page → writeback → bio
- Read: Page cache miss → bio → driver
- `sync`와 `fsync`의 차이

#### 실험
```bash
# FIO로 성능 테스트
fio --name=randwrite --ioengine=libaio --iodepth=16 \
    --rw=randwrite --bs=4k --direct=1 --size=128M \
    --numjobs=1 --runtime=30 --filename=/dev/ramdisk

# dmesg로 I/O 경로 추적
dmesg -w
```

#### 디버깅 팁
- `blk_mq_tagset` 설정 확인
- `queue_depth`, `nr_hw_queues` 튜닝
- `printk`로 각 단계 로깅

#### 체크포인트
- [ ] bio와 request의 차이 설명 가능
- [ ] blk-mq의 동작 방식 설명 가능
- [ ] Page cache가 I/O에 미치는 영향 이해

---

### Step 4: 차별화 기능 추가

#### Option 1: I/O Latency 측정
```c
struct ramdisk_stats {
    u64 read_count;
    u64 write_count;
    u64 total_read_latency_ns;
    u64 total_write_latency_ns;
};

static blk_status_t ramdisk_queue_rq(...)
{
    ktime_t start = ktime_get();

    // I/O 처리...

    u64 latency = ktime_to_ns(ktime_sub(ktime_get(), start));
    stats.total_read_latency_ns += latency;
}
```

**sysfs 노출**:
```bash
cat /sys/block/ramdisk/stat
# reads: 1234, avg_latency: 150ns
# writes: 5678, avg_latency: 200ns
```

#### Option 2: 에러 시뮬레이션
```c
// 특정 섹터에서 의도적 실패
if (sector == FAIL_SECTOR) {
    blk_mq_end_request(rq, BLK_STS_IOERR);
    return BLK_STS_IOERR;
}
```

**활용**: 파일시스템의 에러 처리 동작 관찰

#### Option 3: 간단한 Request Reordering
```c
// FIFO → LIFO 또는 sector 기반 정렬
// 실제 I/O scheduler 흉내
```

#### Option 4: 실시간 통계 대시보드 (추천 ⭐⭐⭐⭐⭐)
```bash
/sys/block/ramdisk/
  ├── stat              # 읽기/쓰기 횟수
  ├── latency           # 평균 레이턴시
  ├── throughput        # MB/s
  └── queue_depth       # 현재 큐 깊이
```

**면접 포인트**: "실시간 I/O 메트릭을 sysfs로 노출해서 모니터링 가능하게 했습니다"

#### 체크포인트
- [ ] 최소 1개 이상의 확장 기능 구현
- [ ] sysfs 인터페이스 제공
- [ ] 실제 동작 검증

---

## 테스트

### 기본 테스트
```bash
./test.sh
```

### 성능 테스트 (FIO)
```bash
# Sequential Write
fio --name=seqwrite --rw=write --bs=128k --size=1G \
    --ioengine=libaio --direct=1 --filename=/dev/ramdisk

# Random Read
fio --name=randread --rw=randread --bs=4k --size=512M \
    --ioengine=libaio --iodepth=32 --direct=1 --filename=/dev/ramdisk

# Mixed Workload
fio --name=randrw --rw=randrw --rwmixread=70 --bs=4k \
    --size=512M --ioengine=libaio --iodepth=16 --direct=1 \
    --filename=/dev/ramdisk
```

### 안정성 테스트
```bash
# 동시 다발적 I/O
for i in {1..10}; do
    dd if=/dev/zero of=/mnt/ramdisk/file$i bs=1M count=100 &
done
wait

# 반복 마운트/언마운트
for i in {1..100}; do
    sudo mount /dev/ramdisk /mnt/ramdisk
    echo "test $i" > /mnt/ramdisk/test
    sudo umount /mnt/ramdisk
done
```

---

## 학습 자료

### 문서
- [Linux Kernel Block Layer](https://www.kernel.org/doc/html/latest/block/index.html)
- [blk-mq Design](https://www.kernel.org/doc/html/latest/block/blk-mq.html)
- [Understanding the Linux Kernel - Block Devices](https://www.oreilly.com/library/view/understanding-the-linux/0596005652/)

### 참고 구현
- `drivers/block/brd.c` - Linux 커널 RAM 디스크
- `drivers/block/null_blk/` - Null 블록 디바이스 (테스트용)
- `drivers/block/loop.c` - Loop 디바이스

### 도구
- `blktrace` - Block layer I/O 추적
- `iostat` - I/O 통계
- `perf` - 성능 프로파일링
- `fio` - 유연한 I/O 테스터

---

## 트러블슈팅

### "디바이스가 /dev에 나타나지 않음"
```bash
# major/minor 번호 확인
cat /proc/devices | grep ramdisk

# 수동으로 디바이스 노드 생성
sudo mknod /dev/ramdisk b <major> 0
```

### "mkfs 시 'No such file or directory'"
- `gendisk->flags`에 `GENHD_FL_NO_PART_SCAN` 설정 확인
- `device_add_disk()` 호출 여부 확인

### "Kernel panic 또는 Oops"
```bash
# 커널 로그 확인
dmesg | tail -50

# NULL 포인터 역참조 체크
# 모든 포인터 초기화 확인
# request_queue, gendisk, tagset 순서 확인
```

---

## 기여

기여, 이슈 제기, 기능 요청을 환영합니다! [이슈 페이지](../../issues)를 확인하거나 풀 리퀘스트를 제출해주세요.

---

## 라이선스

GPL-2.0 (Linux Kernel과 동일)

