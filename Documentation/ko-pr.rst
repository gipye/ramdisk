===============================================
Persistent Reservations를 위한 블록 계층 지원
===============================================

Linux 커널은 SCSI와 같이 이를 지원하는 블록 장치에 매핑되는 간소화된
Persistent Reservations를 위한 사용자 공간 인터페이스를 지원합니다.
Persistent Reservations는 공유 스토리지 설정에서 특정 개시자로 블록 장치에
대한 액세스를 제한할 수 있게 합니다.

이 문서는 지원되는 ioctl 명령에 대한 일반적인 개요를 제공합니다.
더 자세한 참조를 위해서는 SCSI Primary Commands 표준, 특히 Reservations에
관한 섹션과 "PERSISTENT RESERVE IN" 및 "PERSISTENT RESERVE OUT" 명령을
참조하십시오.

모든 구현은 예약이 전원 손실에서도 유지되고 다중 경로 환경의 모든 연결을
포괄할 것으로 예상됩니다. 이러한 동작은 SPC에서는 선택사항이지만 Linux에서는
자동으로 적용됩니다.


다음 유형의 예약이 지원됩니다:
--------------------------------------------------

 - PR_WRITE_EXCLUSIVE
	예약을 소유한 개시자만 장치에 쓸 수 있습니다. 모든 개시자가 장치에서
	읽을 수 있습니다.

 - PR_EXCLUSIVE_ACCESS
	예약을 소유한 개시자만 장치에 액세스할 수 있습니다.

 - PR_WRITE_EXCLUSIVE_REG_ONLY
	등록된 키를 가진 개시자만 장치에 쓸 수 있고, 모든 개시자가 장치에서
	읽을 수 있습니다.

 - PR_EXCLUSIVE_ACCESS_REG_ONLY
	등록된 키를 가진 개시자만 장치에 액세스할 수 있습니다.

 - PR_WRITE_EXCLUSIVE_ALL_REGS

	등록된 키를 가진 개시자만 장치에 쓸 수 있고, 모든 개시자가 장치에서
	읽을 수 있습니다.
	등록된 키를 가진 모든 개시자는 예약 보유자로 간주됩니다.
	이 유형을 사용하려면 예약 보유자의 의미에 대해 SPC 사양을 참조하십시오.

 - PR_EXCLUSIVE_ACCESS_ALL_REGS
	등록된 키를 가진 개시자만 장치에 액세스할 수 있습니다.
	등록된 키를 가진 모든 개시자는 예약 보유자로 간주됩니다.
	이 유형을 사용하려면 예약 보유자의 의미에 대해 SPC 사양을 참조하십시오.


다음 ioctl이 지원됩니다:
----------------------------------

1. IOC_PR_REGISTER
^^^^^^^^^^^^^^^^^^

이 ioctl 명령은 new_key 인수가 null이 아닌 경우 새 예약을 등록합니다. 기존
예약이 없는 경우 old_key는 0이어야 하며, 기존 예약을 교체해야 하는 경우
old_key는 이전 예약 키를 포함해야 합니다.

new_key 인수가 0이면 old_key에 전달된 기존 예약을 등록 해제합니다.


2. IOC_PR_RESERVE
^^^^^^^^^^^^^^^^^

이 ioctl 명령은 장치를 예약하고 type 인수를 기반으로 다른 장치에 대한 액세스를
제한합니다. key 인수는 IOC_PR_REGISTER, IOC_PR_REGISTER_IGNORE,
IOC_PR_PREEMPT 또는 IOC_PR_PREEMPT_ABORT 명령으로 획득한 장치에 대한 기존
예약 키여야 합니다.


3. IOC_PR_RELEASE
^^^^^^^^^^^^^^^^^

이 ioctl 명령은 key와 flags로 지정된 예약을 해제하고 그에 따른 액세스 제한을
제거합니다.


4. IOC_PR_PREEMPT
^^^^^^^^^^^^^^^^^

이 ioctl 명령은 old_key가 참조하는 기존 예약을 해제하고 예약 키 new_key에 대한
type의 새 예약으로 대체합니다.


5. IOC_PR_PREEMPT_ABORT
^^^^^^^^^^^^^^^^^^^^^^^

이 ioctl 명령은 IOC_PR_PREEMPT와 유사하게 작동하지만 old_key로 식별되는 연결을
통해 전송된 미처리 명령도 중단합니다.

6. IOC_PR_CLEAR
^^^^^^^^^^^^^^^

이 ioctl 명령은 key와 장치에 등록된 다른 예약 키를 모두 등록 해제하고 기존
예약을 삭제합니다.


플래그
-----

모든 ioctl에는 flag 필드가 있습니다. 현재 하나의 플래그만 지원됩니다:

 - PR_FL_IGNORE_KEY
	기존 예약 키를 무시합니다. 이것은 IOC_PR_REGISTER에서 일반적으로 지원되며,
	일부 구현은 IOC_PR_RESERVE에 대해 플래그를 지원할 수 있습니다.

알 수 없는 모든 플래그에 대해 커널은 -EOPNOTSUPP를 반환합니다.
