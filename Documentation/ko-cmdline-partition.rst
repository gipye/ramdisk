==============================================
임베디드 장치 명령줄 파티션 구문 분석
==============================================

"blkdevparts" 명령줄 옵션은 커널 명령줄에서 블록 장치 파티션 테이블을 읽는 지원을
추가합니다.

일반적으로 고정 블록(eMMC) 임베디드 장치에 사용됩니다. MBR이 없으므로 저장 공간을
절약합니다. 부트로더는 블록 장치의 데이터 절대 주소로 쉽게 액세스할 수 있습니다.
사용자는 파티션을 쉽게 변경할 수 있습니다.

명령줄의 형식은 mtdparts와 같습니다:

blkdevparts=<blkdev-def>[;<blkdev-def>]
  <blkdev-def> := <blkdev-id>:<partdef>[,<partdef>]
    <partdef> := <size>[@<offset>](part-name)

<blkdev-id>
    블록 장치 디스크 이름. 임베디드 장치는 고정 블록 장치를 사용합니다.
    디스크 이름도 고정되어 있습니다. 예: mmcblk0, mmcblk1, mmcblk0boot0.

<size>
    파티션 크기, 바이트 단위. 예: 512, 1m, 1G.
    크기는 다음의 선택적 접미사(대문자 또는 소문자)를 포함할 수 있습니다:

      K, M, G, T, P, E.

    "-"는 남은 모든 공간을 나타내는 데 사용됩니다.

<offset>
    파티션 시작 주소, 바이트 단위.
    offset은 다음의 선택적 접미사(대문자 또는 소문자)를 포함할 수 있습니다:

      K, M, G, T, P, E.

(part-name)
    파티션 이름. 커널은 "PARTNAME"과 함께 uevent를 전송합니다. 응용 프로그램은
    "PARTNAME" 이름으로 블록 장치 파티션에 대한 링크를 생성할 수 있습니다.
    사용자 공간 응용 프로그램은 파티션 이름으로 파티션에 액세스할 수 있습니다.

예:

    eMMC 디스크 이름은 "mmcblk0" 및 "mmcblk0boot0"입니다.

  bootargs::

    'blkdevparts=mmcblk0:1G(data0),1G(data1),-;mmcblk0boot0:1m(boot),-(kernel)'

  dmesg::

    mmcblk0: p1(data0) p2(data1) p3()
    mmcblk0boot0: p1(boot) p2(kernel)
