# 드라이버 내부 동작 설명

RAM 블록 디바이스 드라이버가 커널 내부에서 어떻게 동작하는지, 각 함수가 어떤 커널 서브시스템을 타고 실행되는지 설명합니다.

---

## 전체 I/O 흐름

`write("Hello")` 한 번이 RAM에 저장되기까지의 경로:

```
유저 프로세스
    │  write(fd, "Hello", 5)
    ▼
VFS (Virtual File System)
    │  파일 → inode → 어느 블록에 쓸지 계산
    ▼
Page Cache
    │  메모리에 "Hello" 올려두고 dirty 표시
    │  (writeback 타이머가 만료되면 아래로 내려보냄)
    ▼
Block Layer
    │  bio 생성: { sector: 1024, data: page, op: WRITE }
    ▼
blk-mq (Block Multi-Queue)
    │  CPU별 소프트웨어 큐에 bio 삽입
    │  스케줄러가 병합/정렬 후 하드웨어 큐로 dispatch
    ▼
ramdisk_queue_rq()        ← 드라이버 진입점
    │
    ▼
ramdisk_do_bvec()
    │  memcpy("Hello" → rd->data + offset)
    ▼
vmalloc 영역 (실제 RAM)
```

물리 디스크 드라이버였다면 `ramdisk_do_bvec()` 자리에 DMA 전송이나 NVMe 커맨드 전송이 들어갑니다. 우리 드라이버는 그 자리를 `memcpy`로 대체한 것입니다.

---

## 모듈 초기화: `ramdisk_init()`

`insmod ramdisk.ko` 를 실행하면 호출됩니다.

### 1단계 — RAM 할당

```c
rd->data = vmalloc(rd->size);
```

- `vmalloc`: 연속적이지 않은 물리 메모리를 가상 주소 공간에서 연속으로 보이게 묶어 할당합니다.
- `kmalloc`과 달리 수십~수백 MB도 할당 가능합니다 (물리 연속성 불필요).
- 이 `rd->data` 포인터가 가리키는 영역이 디스크의 실제 저장 공간입니다.

### 2단계 — blk-mq 설정

```c
rd->tag_set.ops          = &ramdisk_mq_ops;   // 처리 함수 등록
rd->tag_set.nr_hw_queues = 1;                  // 하드웨어 큐 개수
rd->tag_set.queue_depth  = 128;               // 큐당 최대 동시 요청 수
rd->tag_set.flags        = BLK_MQ_F_SHOULD_MERGE; // 인접 요청 병합 허용
blk_mq_alloc_tag_set(&rd->tag_set);
```

blk-mq에게 "이 디바이스의 I/O 처리 함수는 `ramdisk_queue_rq`다"라고 등록합니다.  
실제 NVMe SSD는 `nr_hw_queues`가 수십 개에 달해 CPU별로 병렬 처리합니다.

### 3단계 — gendisk 생성

```c
rd->disk = blk_mq_alloc_disk(&rd->tag_set, rd);
```

- `gendisk`는 커널이 하나의 블록 디바이스를 표현하는 구조체입니다.
- 두 번째 인자 `rd`는 `disk->private_data`에 저장되어, 나중에 I/O 요청 처리 시 드라이버 컨텍스트를 꺼내는 데 사용합니다.

### 4단계 — 커널에 등록

```c
device_add_disk(NULL, rd->disk, ramdisk_attr_groups);
```

이 호출 한 번으로:
- `/dev/ramdisk` 파일 생성
- `/sys/block/ramdisk/` sysfs 디렉토리 등록
- 이 시점부터 `lsblk`, `mkfs`, `mount` 등이 디바이스를 인식합니다.

---

## I/O 요청 처리: `ramdisk_queue_rq()`

커널 blk-mq가 I/O 요청을 처리할 준비가 되면 이 함수를 호출합니다.

```c
static blk_status_t ramdisk_queue_rq(struct blk_mq_hw_ctx *hctx,
                                      const struct blk_mq_queue_data *bd)
```

### 드라이버 컨텍스트 복원

```c
struct ramdisk_dev *rd = req->q->queuedata;
```

커널이 넘겨준 `req`(요청 객체)에서 우리의 `rd` 구조체 포인터를 꺼냅니다.  
`blk_mq_alloc_disk(tag_set, rd)` 때 두 번째 인자로 넣었던 값이 여기서 나옵니다.

```
req->q (request_queue)
    └─ queuedata → ramdisk_dev *rd
                       ├─ data (vmalloc RAM)
                       ├─ disk (gendisk)
                       └─ reads/writes (통계)
```

### 요청 시작 알림

```c
blk_mq_start_request(req);
```

커널에게 "이 요청 처리를 시작합니다"라고 알립니다. 이 시점부터 요청 타임아웃 카운터가 시작됩니다.

### 범위 검사

```c
if (blk_rq_pos(req) + blk_rq_sectors(req) > get_capacity(rd->disk))
    blk_mq_end_request(req, BLK_STS_IOERR);
```

요청 범위가 디스크 크기를 초과하는지 확인합니다. 예를 들어 256MB 디스크에 300MB 위치 접근 시도 시 I/O 오류를 반환합니다.

### 세그먼트 순회

```c
rq_for_each_segment(bvec, req, iter) {
    ramdisk_do_bvec(...);
    sector += bvec.bv_len >> SECTOR_SHIFT;
}
```

하나의 요청(`req`)은 여러 개의 `bio_vec` 조각으로 구성됩니다.

```
request
├─ bio_vec[0]: { page: 0xffff..a0, offset: 0,    len: 4096 }
├─ bio_vec[1]: { page: 0xffff..b0, offset: 0,    len: 4096 }
└─ bio_vec[2]: { page: 0xffff..c0, offset: 0,    len: 1024 }
```

각 `bio_vec`을 순서대로 처리하면서 `sector` 오프셋을 증가시킵니다.

---

## 실제 데이터 복사: `ramdisk_do_bvec()`

```c
static void ramdisk_do_bvec(struct ramdisk_dev *rd, struct page *page,
                             unsigned int len, unsigned int off,
                             blk_opf_t op, sector_t sector)
```

### 섹터 → 바이트 오프셋 변환

```c
u64 disk_off = sector * SECTOR_SIZE;   // 512바이트 단위 → 바이트
```

섹터 번호 1024 → 바이트 오프셋 524288 (512KB).

### 페이지 매핑

```c
mem = kmap_local_page(page);
// ... 작업 ...
kunmap_local(mem);
```

- `page`는 물리 메모리 페이지를 나타내는 구조체이며, 직접 포인터로 접근할 수 없습니다.
- `kmap_local_page`: 이 CPU의 임시 가상 주소에 매핑하여 접근 가능한 포인터를 반환합니다.
- 반드시 `kunmap_local`로 매핑을 해제해야 합니다 (해제 안 하면 매핑 슬롯 고갈).

### 읽기/쓰기

```c
if (op_is_write(op)) {
    memcpy(rd->data + disk_off, mem + off, len);   // 유저 데이터 → RAM
} else {
    memcpy(mem + off, rd->data + disk_off, len);   // RAM → 유저 메모리
}
```

물리 디스크 드라이버에서 이 자리를 대체하는 것들:

| 디바이스 종류 | 실제 동작 |
|---|---|
| HDD | DMA 전송 명령 발행, 인터럽트 대기 |
| NVMe SSD | NVMe submission queue에 커맨드 삽입 |
| 우리 드라이버 | `memcpy` (메모리 복사) |

---

## sysfs 통계: `sysfs.c`

### 매크로가 하는 일

```c
static DEVICE_ATTR_RO(rd_reads);
```

이 한 줄이 다음을 자동 생성합니다:
- `struct device_attribute dev_attr_rd_reads`
- `cat /sys/block/ramdisk/rd_reads` 시 `rd_reads_show()` 호출 연결

### 드라이버 구조체 역추적

```c
struct ramdisk_dev *rd = dev_from_disk(dev_to_disk(dev));
```

sysfs 콜백은 `struct device *dev`를 받습니다. 여기서 우리의 `rd`를 꺼내는 과정:

```
struct device *dev
    └─ dev_to_disk()  →  struct gendisk *disk
                              └─ disk->private_data  →  struct ramdisk_dev *rd
```

`private_data`에 `rd`를 넣어둔 것이 `blk_mq_alloc_disk(tag_set, rd)` 에서였습니다.

---

## 모듈 해제: `ramdisk_exit()`

`rmmod ramdisk` 시 호출됩니다. **초기화의 역순**으로 해제해야 합니다.

```c
del_gendisk(rd_dev->disk);        // /dev/ramdisk 제거, 새 I/O 차단
put_disk(rd_dev->disk);           // gendisk 참조 카운트 감소 → 0이면 메모리 해제
blk_mq_free_tag_set(&rd_dev->tag_set);  // blk-mq 큐 해제
vfree(rd_dev->data);              // RAM 데이터 해제
kfree(rd_dev);                    // ramdisk_dev 구조체 해제
```

역순이 중요한 이유: `del_gendisk` 전에 `vfree`하면 아직 처리 중인 I/O가 해제된 메모리에 접근하여 커널 패닉이 발생합니다.

---

## `goto` 에러 처리 패턴

커널 드라이버의 관용적 초기화 에러 처리입니다.

```c
rd->data = vmalloc(...);
if (!rd->data) { ret = -ENOMEM; goto err_data; }

ret = blk_mq_alloc_tag_set(&rd->tag_set);
if (ret) goto err_tag_set;

rd->disk = blk_mq_alloc_disk(...);
if (IS_ERR(rd->disk)) { ret = PTR_ERR(rd->disk); goto err_disk; }

ret = device_add_disk(...);
if (ret) goto err_add_disk;

return 0;   // 성공

err_add_disk:  put_disk(rd->disk);
err_disk:      blk_mq_free_tag_set(&rd->tag_set);
err_tag_set:   vfree(rd->data);
err_data:      kfree(rd);
               return ret;
```

각 단계가 실패하면 그 시점까지 성공한 것들만 역순으로 정리하고 반환합니다. 중첩 `if-else`보다 훨씬 읽기 쉽고, 커널 코드 전반에서 사용되는 표준 패턴입니다.
