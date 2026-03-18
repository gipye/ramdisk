# RAM Block Device Driver — 설계 문서

**날짜**: 2026-03-18
**목적**: 학습 + 실용 도구 + 교육/데모
**대상**: 커널 드라이버 입문~중급자

---

## 목표

Linux 커널 Block I/O 서브시스템을 완전히 통합한 RAM 기반 블록 디바이스 드라이버 구현.
ext4/xfs 포맷 및 마운트, sysfs 통계, 모듈 파라미터를 모두 지원한다.

---

## 개발 환경

| 항목 | 내용 |
|------|------|
| 개발 서버 | Ubuntu 24.04, 커널 6.8.0-94-generic |
| 빌드 | 개발 서버에서 `make` |
| 테스트 | 개발 서버 안에서 QEMU VM으로 격리 |
| VM 접근 | SSH 포트포워딩 (localhost:2222) |

---

## 디렉토리 구조

```
/root/ramdisk/
├── src/
│   ├── ramdisk.c        # 메인 드라이버
│   ├── ramdisk.h        # 구조체/상수 정의
│   └── sysfs.c          # sysfs 통계 인터페이스
├── test/
│   └── test_ramdisk.sh  # VM에서 실행할 테스트 스크립트
├── scripts/
│   └── setup-qemu.sh    # QEMU VM 자동 세팅 스크립트
├── docs/
│   └── plans/
│       └── 2026-03-18-ramdisk-design.md
├── Makefile
├── Documentation/
└── README.md
```

---

## 핵심 데이터 구조

```c
struct ramdisk_dev {
    u8         *data;          // vmalloc으로 할당된 실제 RAM
    u64         size;          // 바이트 단위 크기
    spinlock_t  lock;
    struct gendisk        *disk;
    struct blk_mq_tag_set  tag_set;

    // sysfs 통계
    atomic64_t  reads;
    atomic64_t  writes;
    atomic64_t  read_bytes;
    atomic64_t  write_bytes;
};
```

---

## 초기화 / 정리 순서

**초기화 (순서 엄수):**
1. `vmalloc(size_mb * 1024 * 1024)` — RAM 할당
2. `blk_mq_alloc_tag_set()` — blk-mq 설정
3. `blk_mq_alloc_disk()` — gendisk 생성
4. `add_disk()` — 커널에 블록 디바이스 등록

**정리 (역순 엄수):**
1. `del_gendisk()`
2. `put_disk()`
3. `blk_mq_free_tag_set()`
4. `vfree()`

에러 처리는 `goto` 패턴으로 역순 정리:

```c
data = vmalloc(...);
if (!data) { ret = -ENOMEM; goto err_data; }

disk = blk_mq_alloc_disk(...);
if (!disk) { ret = -ENOMEM; goto err_disk; }

// ...

err_disk:
    vfree(data);
err_data:
    return ret;
```

---

## blk-mq 요청 처리

CPU 코어별 큐를 나눠 병렬 처리. 핵심 함수 하나만 구현:

```c
static blk_status_t ramdisk_queue_rq(struct blk_mq_hw_ctx *hctx,
                                      const struct blk_mq_queue_data *bd);
```

처리 흐름:
```
커널 I/O 요청 → ramdisk_queue_rq() → memcpy(data + offset, buf) → blk_mq_end_request()
```

에러 처리:
- 범위 초과 요청: `blk_mq_end_request(req, BLK_STS_IOERR)`

---

## sysfs 통계

`/sys/block/ramdisk/` 아래 읽기 전용 파일:

```
rd_reads        — 총 읽기 횟수
rd_writes       — 총 쓰기 횟수
rd_read_bytes   — 총 읽은 바이트
rd_write_bytes  — 총 쓴 바이트
```

구현: `sysfs.c`에 각 파일마다 `show` 함수 + `DEVICE_ATTR_RO` 매크로.

---

## 모듈 파라미터

```c
static int size_mb = 256;
module_param(size_mb, int, 0444);
MODULE_PARM_DESC(size_mb, "Size of RAM disk in MB (default: 256)");
```

---

## 테스트 계획 (`test/test_ramdisk.sh`)

1. `/dev/ramdisk` 존재 확인 (`lsblk`)
2. `mkfs.ext4` 포맷 → 마운트 → 파일 쓰기/읽기 검증
3. sysfs 통계 확인 (reads/writes > 0)
4. umount → rmmod → 재로드 반복
5. 경계값 테스트 (대용량 파일, 동시 접근)

---

## 워크플로우 요약

```bash
# 개발 서버에서
make
scp ramdisk.ko qemu-vm:/tmp/

# VM에서 (SSH)
sudo insmod /tmp/ramdisk.ko size_mb=256
sudo ./test/test_ramdisk.sh
sudo rmmod ramdisk
```
