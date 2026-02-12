===================
스케줄러 전환하기
===================

각 IO 큐는 이와 연관된 IO 스케줄러 조정 가능 항목 세트를 가지고 있습니다. 이러한
조정 가능 항목들은 IO 스케줄러가 작동하는 방식을 제어합니다. 다음 경로에서 이러한
항목을 찾을 수 있습니다::

	/sys/block/<device>/queue/iosched

sysfs가 /sys에 마운트되어 있다고 가정합니다. sysfs가 마운트되어 있지 않다면,
다음과 같이 입력하여 마운트할 수 있습니다::

	# mount none /sys -t sysfs

주어진 블록 장치에 대해 IO 스케줄러를 즉시 변경하여 mq-deadline, none, bfq 또는
kyber 스케줄러 중 하나를 선택할 수 있으며, 이는 해당 장치의 처리량을 향상시킬 수
있습니다.

특정 스케줄러를 설정하려면, 다음과 같이 하면 됩니다::

	echo SCHEDNAME > /sys/block/DEV/queue/scheduler

여기서 SCHEDNAME은 정의된 IO 스케줄러의 이름이고, DEV는 장치 이름입니다
(hda, hdb, sga 또는 여러분이 가진 것).

정의된 스케줄러 목록은 단순히 "cat /sys/block/DEV/queue/scheduler"를 실행하여
확인할 수 있습니다 - 유효한 이름 목록이 표시되며, 현재 선택된 스케줄러는 대괄호로
표시됩니다::

  # cat /sys/block/sda/queue/scheduler
  [mq-deadline] kyber bfq none
  # echo none >/sys/block/sda/queue/scheduler
  # cat /sys/block/sda/queue/scheduler
  [none] mq-deadline kyber bfq
