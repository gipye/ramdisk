.. SPDX-License-Identifier: GPL-2.0

===========================================
사용자 공간 블록 장치 드라이버 (ublk 드라이버)
===========================================

개요
========

ublk는 사용자 공간에서 블록 장치 로직을 구현하기 위한 일반 프레임워크입니다. 그 배경에
있는 동기는 loop, nbd 및 유사한 가상 블록 드라이버를 사용자 공간으로 이동하는 것이
매우 유용할 수 있다는 것입니다. 이는 ublk-qcow2와 같은 새로운 가상 블록 장치를
구현하는 데 도움이 될 수 있습니다(커널에서 qcow2 드라이버를 구현하려는 여러 시도가
있습니다).

사용자 공간 블록 장치가 매력적인 이유:

- 많은 프로그래밍 언어로 작성할 수 있습니다.
- 커널에서 사용할 수 없는 라이브러리를 사용할 수 있습니다.
- 응용 프로그램 개발자에게 익숙한 도구로 디버그할 수 있습니다.
- 충돌이 커널 패닉을 일으키지 않습니다.
- 버그가 커널 코드의 버그보다 보안 영향이 낮을 가능성이 있습니다.
- 커널과 독립적으로 설치 및 업데이트할 수 있습니다.
- 테스트/디버그 목적으로 사용자 지정 매개변수/설정으로 블록 장치를 쉽게 시뮬레이션하는
  데 사용할 수 있습니다.

ublk 블록 장치(``/dev/ublkb*``)는 ublk 드라이버에 의해 추가됩니다. 장치에 대한 모든
IO 요청은 ublk 사용자 공간 프로그램으로 전달됩니다. 편의상 이 문서에서는 ``ublk server``가
일반 ublk 사용자 공간 프로그램을 나타냅니다. ``ublksrv`` [#userspace]_는 그러한 구현
중 하나입니다. 특정 사용자 블록 장치를 편리하게 개발하기 위한 ``libublksrv`` [#userspace_lib]_
라이브러리를 제공하며 loop 및 null과 같은 일반 유형 블록 장치도 포함되어 있습니다.
Richard W.M. Jones는 ``libublksrv`` [#userspace_lib]_를 기반으로 사용자 공간 nbd
장치 ``nbdublk`` [#userspace_nbdublk]_를 작성했습니다.

IO가 사용자 공간에서 처리된 후 결과가 드라이버로 다시 커밋되어 요청 주기가 완료됩니다.
이러한 방식으로 모든 특정 IO 처리 로직은 사용자 공간에서 완전히 수행됩니다. 예를 들어
loop의 IO 처리, NBD의 IO 통신 또는 qcow2의 IO 매핑입니다.

``/dev/ublkb*``는 blk-mq 요청 기반 드라이버에 의해 구동됩니다. 각 요청은 큐 전체의
고유한 태그로 할당됩니다. ublk 서버는 각 IO에 고유한 태그를 할당하며, 이는
``/dev/ublkb*``의 IO와 1:1로 매핑됩니다.

IO 요청 전달과 IO 처리 결과 커밋은 모두 ``io_uring`` 패스스루 명령을 통해 수행됩니다.
그래서 ublk도 io_uring 기반 블록 드라이버 중 하나입니다. io_uring 패스스루 명령을
사용하면 블록 IO보다 더 나은 IOPS를 제공할 수 있다는 것이 관찰되었습니다. 이것이
ublk가 사용자 공간 블록 장치의 고성능 구현 중 하나인 이유입니다: IO 요청 통신이
io_uring으로 수행될 뿐만 아니라 ublk 서버에서 선호되는 IO 처리도 io_uring 기반 접근
방식입니다.

ublk는 ublk 블록 장치 매개변수를 설정/가져오는 제어 인터페이스를 제공합니다. 인터페이스는
확장 가능하고 kabi 호환 가능합니다: 기본적으로 ublk 요청 큐의 매개변수 또는 ublk 일반
기능 매개변수는 인터페이스를 통해 설정/가져올 수 있습니다. 따라서 ublk는 일반 사용자 공간
블록 장치 프레임워크입니다. 예를 들어 사용자 공간에서 지정된 블록 매개변수로 ublk
장치를 설정하는 것이 쉽습니다.

ublk 사용
==========

ublk는 실제 블록 장치 로직을 처리하기 위해 사용자 공간 ublk 서버가 필요합니다.

아래는 ``ublksrv``를 사용하여 ublk 기반 loop 장치를 제공하는 예입니다.

- 장치 추가::

     ublk add -t loop -f ublk-loop.img

- xfs로 포맷한 다음 사용::

     mkfs.xfs /dev/ublkb0
     mount /dev/ublkb0 /mnt
     # 아무거나 하세요. 모든 IO는 io_uring으로 처리됩니다.
     ...
     umount /mnt

- 정보와 함께 장치 나열::

     ublk list

- 장치 삭제::

     ublk del -a
     ublk del -n $ublk_dev_id

사용 세부 정보는 ``ublksrv`` [#userspace_readme]_의 README를 참조하십시오.

설계
======

제어 평면
-------------

ublk 드라이버는 여러 제어 명령을 통해 ublk 장치를 관리하고 제어하기 위한 전역 misc
장치 노드(``/dev/ublk-control``)를 제공합니다:

- ``UBLK_CMD_ADD_DEV``

  IO 명령 통신과 관련하여 ublk 서버와 통신하는 ublk char 장치(``/dev/ublkc*``)를
  추가합니다. 기본 장치 정보는 이 명령과 함께 전송됩니다. ``nr_hw_queues``, ``queue_depth``
  및 최대 IO 요청 버퍼 크기와 같은 ``ublksrv_ctrl_dev_info``의 UAPI 구조를 설정하며,
  이 정보는 드라이버와 협상되어 서버로 다시 전송됩니다. 이 명령이 완료되면 기본 장치
  정보는 불변입니다.

- ``UBLK_CMD_SET_PARAMS`` / ``UBLK_CMD_GET_PARAMS``

  장치의 매개변수를 설정하거나 가져옵니다. 일반 기능 관련 또는 요청 큐 제한 관련일
  수 있지만 IO 로직별일 수는 없습니다. 드라이버는 어떤 IO 로직도 처리하지 않기 때문입니다.
  이 명령은 ``UBLK_CMD_START_DEV``를 보내기 전에 전송되어야 합니다.

- ``UBLK_CMD_START_DEV``

  서버가 사용자 공간 리소스(예: ublk IO 처리를 위한 큐당 pthread 및 io_uring 생성)를
  준비한 후 이 명령이 드라이버로 전송되어 ``/dev/ublkb*``를 할당하고 노출합니다.
  ``UBLK_CMD_SET_PARAMS``를 통해 설정된 매개변수는 장치 생성에 적용됩니다.

- ``UBLK_CMD_STOP_DEV``

  ``/dev/ublkb*``의 IO를 중단하고 장치를 제거합니다. 이 명령이 반환되면 ublk 서버는
  리소스(예: 큐당 pthread 및 io_uring 파괴)를 해제합니다.

- ``UBLK_CMD_DEL_DEV``

  ``/dev/ublkc*``를 제거합니다. 이 명령이 반환되면 할당된 ublk 장치 번호를 재사용할
  수 있습니다.

- ``UBLK_CMD_GET_QUEUE_AFFINITY``

  ``/dev/ublkc``가 추가되면 드라이버는 블록 계층 tagset을 생성하므로 각 큐의 선호도
  정보를 사용할 수 있습니다. 서버는 ``UBLK_CMD_GET_QUEUE_AFFINITY``를 전송하여 큐
  선호도 정보를 검색합니다. IO pthread를 선호 CPU와 바인딩하고 IO 스레드 컨텍스트에
  버퍼를 할당하려고 시도하는 것과 같이 큐당 컨텍스트를 효율적으로 설정할 수 있습니다.

- ``UBLK_CMD_GET_DEV_INFO``

  ``ublksrv_ctrl_dev_info``를 통해 장치 정보를 검색합니다. IO 타겟별 정보를 사용자
  공간에 저장하는 것은 서버의 책임입니다.

- ``UBLK_CMD_GET_DEV_INFO2``
  ``UBLK_CMD_GET_DEV_INFO``와 동일한 목적이지만 ublk 서버는 권한 확인을 위해 커널에
  ``/dev/ublkc*``의 char 장치 경로를 제공해야 하며, 이 명령은 비특권 ublk 장치를
  지원하기 위해 추가되었으며 ``UBLK_F_UNPRIVILEGED_DEV``와 함께 도입되었습니다.
  요청된 장치를 소유한 사용자만 장치 정보를 검색할 수 있습니다.

  사용자 공간/커널 호환성을 처리하는 방법:

  1) 커널이 ``UBLK_F_UNPRIVILEGED_DEV``를 처리할 수 있는 경우

    ublk 서버가 ``UBLK_F_UNPRIVILEGED_DEV``를 지원하는 경우:

    ublk 서버는 ``UBLK_CMD_GET_DEV_INFO2``를 전송해야 합니다. 비특권 응용 프로그램이
    현재 사용자가 소유한 장치를 쿼리해야 할 때마다 응용 프로그램은 ``UBLK_F_UNPRIVILEGED_DEV``가
    설정되었는지 알 수 없으므로(기능 정보가 상태 비저장이므로) 항상 ``UBLK_CMD_GET_DEV_INFO2``를
    통해 검색해야 합니다.

    ublk 서버가 ``UBLK_F_UNPRIVILEGED_DEV``를 지원하지 않는 경우:

    ``UBLK_CMD_GET_DEV_INFO``는 항상 커널로 전송되며 UBLK_F_UNPRIVILEGED_DEV 기능은
    사용자에게 사용할 수 없습니다.

  2) 커널이 ``UBLK_F_UNPRIVILEGED_DEV``를 처리할 수 없는 경우

    ublk 서버가 ``UBLK_F_UNPRIVILEGED_DEV``를 지원하는 경우:

    ``UBLK_CMD_GET_DEV_INFO2``가 먼저 시도되고 실패하면 ``UBLK_F_UNPRIVILEGED_DEV``를
    설정할 수 없으므로 ``UBLK_CMD_GET_DEV_INFO``를 재시도해야 합니다.

    ublk 서버가 ``UBLK_F_UNPRIVILEGED_DEV``를 지원하지 않는 경우:

    ``UBLK_CMD_GET_DEV_INFO``는 항상 커널로 전송되며 ``UBLK_F_UNPRIVILEGED_DEV``
    기능은 사용자에게 사용할 수 없습니다.

- ``UBLK_CMD_START_USER_RECOVERY``

  이 명령은 ``UBLK_F_USER_RECOVERY`` 기능이 활성화된 경우 유효합니다. 이 명령은
  이전 프로세스가 종료되고 ublk 장치가 정지되고 ``/dev/ublkc*``가 해제된 후 수락됩니다.
  사용자는 ``/dev/ublkc*``를 다시 여는 새 프로세스를 시작하기 전에 이 명령을 전송해야
  합니다. 이 명령이 반환되면 ublk 장치는 새 프로세스에 대해 준비됩니다.

- ``UBLK_CMD_END_USER_RECOVERY``

  이 명령은 ``UBLK_F_USER_RECOVERY`` 기능이 활성화된 경우 유효합니다. 이 명령은
  ublk 장치가 정지되고 새 프로세스가 ``/dev/ublkc*``를 열고 모든 ublk 큐가 준비된
  후 수락됩니다. 이 명령이 반환되면 ublk 장치가 정지 해제되고 새 I/O 요청이 새 프로세스로
  전달됩니다.

- 사용자 복구 기능 설명

  사용자 복구를 위해 두 가지 새로운 기능이 추가되었습니다: ``UBLK_F_USER_RECOVERY``
  및 ``UBLK_F_USER_RECOVERY_REISSUE``.

  ``UBLK_F_USER_RECOVERY``가 설정된 경우 하나의 ubq_daemon(ublk 서버의 io 핸들러)이
  죽은 후 ublk는 전체 복구 단계 동안 ``/dev/ublkb*``를 삭제하지 않으며 ublk 장치
  ID가 유지됩니다. 자체 지식으로 장치 컨텍스트를 복구하는 것은 ublk 서버의 책임입니다.
  사용자 공간에 발행되지 않은 요청은 재큐됩니다. 사용자 공간에 발행된 요청은 중단됩니다.

  ``UBLK_F_USER_RECOVERY_REISSUE``가 설정된 경우 하나의 ubq_daemon(ublk 서버의 io
  핸들러)이 죽은 후 ``UBLK_F_USER_RECOVERY``와 달리 사용자 공간에 발행된 요청이
  재큐되고 ``UBLK_CMD_END_USER_RECOVERY`` 처리 후 새 프로세스에 재발행됩니다.
  ``UBLK_F_USER_RECOVERY_REISSUE``는 드라이버가 동일한 I/O 요청을 두 번 발행할 수
  있으므로 이중 쓰기를 허용하는 백엔드를 위해 설계되었습니다. 읽기 전용 FS 또는 VM
  백엔드에 유용할 수 있습니다.

비특권 ublk 장치는 ``UBLK_F_UNPRIVILEGED_DEV``를 전달하여 지원됩니다. 플래그가 설정되면
모든 제어 명령을 비특권 사용자가 전송할 수 있습니다. ``UBLK_CMD_ADD_DEV`` 명령을 제외하고
다른 모든 제어 명령에 대해 지정된 char 장치(``/dev/ublkc*``)에 대한 권한 확인이 ublk
드라이버에 의해 수행됩니다. 이를 위해 char 장치의 경로가 ublk 서버에서 이러한 명령의
페이로드에 제공되어야 합니다. 이러한 방식으로 ublk 장치는 컨테이너 인식이 되며 하나의
컨테이너에서 생성된 장치를 이 컨테이너 내부에서만 제어/액세스할 수 있습니다.

데이터 평면
----------

ublk 서버는 io_uring 패스스루를 통해 IO 명령을 처리하기 위해 큐당 IO pthread 및
io_uring을 생성해야 합니다. 큐당 IO pthread는 IO 처리에 집중하며 제어 및 관리 작업을
처리해서는 안 됩니다.

IO는 고유한 태그로 할당되며, 이는 ``/dev/ublkb*``의 IO 요청과 1:1로 매핑됩니다.

``ublksrv_io_desc``의 UAPI 구조는 드라이버에서 각 IO를 설명하기 위해 정의됩니다.
``/dev/ublkc*``의 고정된 mmapped 영역(배열)이 IO 정보를 서버로 내보내기 위해 제공됩니다.
예: IO 오프셋, 길이, OP/플래그 및 버퍼 주소. 각 ``ublksrv_io_desc`` 인스턴스는 큐
ID와 IO 태그를 통해 직접 인덱싱할 수 있습니다.

다음 IO 명령은 io_uring 패스스루 명령을 통해 통신되며 각 명령은 명령 데이터에 지정된
IO 태그로 IO를 전달하고 결과를 커밋하기 위한 것입니다:

- ``UBLK_IO_FETCH_REQ``

  ``/dev/ublkb*``로 향하는 미래의 들어오는 IO 요청을 가져오기 위해 서버 IO pthread에서
  전송됩니다. 이 명령은 ublk 드라이버가 IO 전달 환경을 설정하기 위해 서버 IO pthread에서
  한 번만 전송됩니다.

- ``UBLK_IO_COMMIT_AND_FETCH_REQ``

  IO 요청이 ``/dev/ublkb*``로 향하면 드라이버는 IO의 ``ublksrv_io_desc``를 지정된
  매핑된 영역에 저장합니다. 그런 다음 이 IO 태그의 이전에 수신된 IO 명령(``UBLK_IO_FETCH_REQ``
  또는 ``UBLK_IO_COMMIT_AND_FETCH_REQ``)이 완료되므로 서버는 io_uring을 통해 IO
  알림을 받습니다.

  서버가 IO를 처리한 후 결과는 ``UBLK_IO_COMMIT_AND_FETCH_REQ``를 다시 전송하여
  드라이버로 다시 커밋됩니다. ublkdrv가 이 명령을 받으면 결과를 구문 분석하고
  ``/dev/ublkb*``에 요청을 완료합니다. 동시에 동일한 IO 태그로 미래의 요청을 가져오기
  위한 환경을 설정합니다. 즉, ``UBLK_IO_COMMIT_AND_FETCH_REQ``는 요청 가져오기와
  IO 결과 커밋 모두에 재사용됩니다.

- ``UBLK_IO_NEED_GET_DATA``

  ``UBLK_F_NEED_GET_DATA``가 활성화된 경우 WRITE 요청은 데이터 복사 없이 먼저 ublk
  서버로 발행됩니다. 그런 다음 ublk 서버의 IO 백엔드는 요청을 받고 데이터 버퍼를
  할당하고 이 새 io 명령 내부에 addr을 포함할 수 있습니다. 커널 드라이버가 명령을
  받으면 요청 페이지에서 이 백엔드의 버퍼로 데이터 복사가 수행됩니다. 마지막으로
  백엔드는 쓸 데이터와 함께 요청을 다시 받고 실제로 요청을 처리할 수 있습니다.

  ``UBLK_IO_NEED_GET_DATA``는 하나의 추가 왕복과 하나의 io_uring_enter() syscall을
  추가합니다. 이것이 성능을 낮출 수 있다고 생각하는 사용자는 UBLK_F_NEED_GET_DATA를
  활성화하지 않아야 합니다. ublk 서버는 기본적으로 각 IO에 대한 IO 버퍼를 미리
  할당합니다. 새 프로젝트는 ublk 드라이버와 통신하기 위해 이 버퍼를 사용하려고
  시도해야 합니다. 그러나 기존 프로젝트는 새 버퍼 인터페이스를 사용할 수 없거나 깨질
  수 있습니다. 그래서 이 명령은 기존 프로젝트가 기존 버퍼를 계속 사용할 수 있도록
  하위 호환성을 위해 추가되었습니다.

- ublk 서버 IO 버퍼와 ublk 블록 IO 요청 간의 데이터 복사

  드라이버는 서버에 오는 IO를 알리기 전에 WRITE의 경우 블록 IO 요청 페이지를 서버
  버퍼(페이지)로 먼저 복사해야 하므로 서버가 WRITE 요청을 처리할 수 있습니다.

  서버가 READ 요청을 처리하고 ``UBLK_IO_COMMIT_AND_FETCH_REQ``를 서버에 전송하면
  ublkdrv는 읽은 서버 버퍼(페이지)를 IO 요청 페이지로 복사해야 합니다.

향후 개발
==================

제로 복사
---------

제로 복사는 nbd, fuse 또는 유사한 드라이버에 대한 일반적인 요구 사항입니다. Xiaoguang이
언급한 문제 [#xiaoguang]_는 사용자 공간에 매핑된 페이지는 기존 mm 인터페이스로 커널에서
더 이상 다시 매핑될 수 없다는 것입니다. 이것은 ``/dev/ublkb*``로 직접 IO를 보낼 때
발생할 수 있습니다. 또한 그는 큰 요청(IO 크기 >= 256 KB)이 제로 복사로부터 많은 이익을
얻을 수 있다고 보고했습니다.


참조
==========

.. [#userspace] https://github.com/ming1/ubdsrv

.. [#userspace_lib] https://github.com/ming1/ubdsrv/tree/master/lib

.. [#userspace_nbdublk] https://gitlab.com/rwmjones/libnbd/-/tree/nbdublk

.. [#userspace_readme] https://github.com/ming1/ubdsrv/blob/master/README

.. [#stefan] https://lore.kernel.org/linux-block/YoOr6jBfgVm8GvWg@stefanha-x1.localdomain/

.. [#xiaoguang] https://lore.kernel.org/linux-block/YoOr6jBfgVm8GvWg@stefanha-x1.localdomain/
