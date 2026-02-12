===================
블록 IO 우선순위
===================


소개
-----

cfq v3(cfq-ts 또는 time sliced cfq라고도 함)의 도입으로 파일 읽기에 대한 기본 IO
우선순위가 지원됩니다. 이를 통해 사용자는 CPU 스케줄링에서 오랫동안 가능했던 것과
유사하게 프로세스 또는 프로세스 그룹에 IO nice를 적용할 수 있습니다. 이 문서는 주로
cfq의 현재 가능성을 자세히 설명합니다. 다른 IO 스케줄러는 지금까지 IO 우선순위를
지원하지 않습니다.

스케줄링 클래스
------------------

CFQ는 프로세스에 대해 IO가 서비스되는 방법을 결정하는 세 가지 일반 스케줄링 클래스를
구현합니다.

IOPRIO_CLASS_RT: 이것은 실시간 IO 클래스입니다. 이 스케줄링 클래스는 시스템의 다른
어떤 것보다 높은 우선순위를 받으며, 이 클래스의 프로세스는 매번 디스크에 대한 첫 번째
액세스를 받습니다. 따라서 약간의 주의를 기울여 사용해야 합니다. 하나의 IO RT 프로세스가
전체 시스템을 굶길 수 있습니다. RT 클래스 내에는 이 프로세스가 각 서비스마다 디스크를
필요로 하는 시간을 정확히 결정하는 8개의 클래스 데이터 레벨이 있습니다. 앞으로 이것은
원하는 데이터 속도를 전달하여 성능에 더 직접적으로 매핑 가능하도록 변경될 수 있습니다.

IOPRIO_CLASS_BE: 이것은 특정 IO 우선순위를 설정하지 않은 모든 프로세스의 기본값인
최선의 노력 스케줄링 클래스입니다. 클래스 데이터는 프로세스가 얻을 IO 대역폭을 결정하며,
CPU nice 레벨에 직접 매핑 가능하지만 더 거칠게 구현됩니다. 0은 가장 높은 BE 우선순위
레벨이고 7이 가장 낮습니다. CPU nice 레벨과 IO nice 레벨 간의 매핑은 다음과 같이
결정됩니다: io_nice = (cpu_nice + 20) / 5.

IOPRIO_CLASS_IDLE: 이것은 유휴 스케줄링 클래스이며, 이 레벨에서 실행되는 프로세스는
다른 누구도 디스크를 필요로 하지 않을 때만 IO 시간을 얻습니다. 유휴 클래스에는 클래스
데이터가 없습니다. 실제로 여기에는 적용되지 않기 때문입니다.

도구
-----

아래의 샘플 ionice 도구를 참조하십시오. 사용법::

	# ionice -c<class> -n<level> -p<pid>

pid가 제공되지 않으면 현재 프로세스가 가정됩니다. IO 우선순위 설정은 fork에 상속되므로
ionice를 사용하여 주어진 레벨에서 프로세스를 시작할 수 있습니다::

	# ionice -c2 -n0 /bin/ls

는 최선의 노력 스케줄링 클래스의 가장 높은 우선순위로 ls를 실행합니다. 실행 중인
프로세스의 경우 대신 pid를 제공할 수 있습니다::

	# ionice -c1 -n2 -p100

는 pid 100을 실시간 스케줄링 클래스, 우선순위 2로 실행하도록 변경합니다.

ionice.c 도구::

  #include <stdio.h>
  #include <stdlib.h>
  #include <errno.h>
  #include <getopt.h>
  #include <unistd.h>
  #include <sys/ptrace.h>
  #include <asm/unistd.h>

  extern int sys_ioprio_set(int, int, int);
  extern int sys_ioprio_get(int, int);

  #if defined(__i386__)
  #define __NR_ioprio_set		289
  #define __NR_ioprio_get		290
  #elif defined(__ppc__)
  #define __NR_ioprio_set		273
  #define __NR_ioprio_get		274
  #elif defined(__x86_64__)
  #define __NR_ioprio_set		251
  #define __NR_ioprio_get		252
  #elif defined(__ia64__)
  #define __NR_ioprio_set		1274
  #define __NR_ioprio_get		1275
  #else
  #error "Unsupported arch"
  #endif

  static inline int ioprio_set(int which, int who, int ioprio)
  {
	return syscall(__NR_ioprio_set, which, who, ioprio);
  }

  static inline int ioprio_get(int which, int who)
  {
	return syscall(__NR_ioprio_get, which, who);
  }

  enum {
	IOPRIO_CLASS_NONE,
	IOPRIO_CLASS_RT,
	IOPRIO_CLASS_BE,
	IOPRIO_CLASS_IDLE,
  };

  enum {
	IOPRIO_WHO_PROCESS = 1,
	IOPRIO_WHO_PGRP,
	IOPRIO_WHO_USER,
  };

  #define IOPRIO_CLASS_SHIFT	13

  const char *to_prio[] = { "none", "realtime", "best-effort", "idle", };

  int main(int argc, char *argv[])
  {
	int ioprio = 4, set = 0, ioprio_class = IOPRIO_CLASS_BE;
	int c, pid = 0;

	while ((c = getopt(argc, argv, "+n:c:p:")) != EOF) {
		switch (c) {
		case 'n':
			ioprio = strtol(optarg, NULL, 10);
			set = 1;
			break;
		case 'c':
			ioprio_class = strtol(optarg, NULL, 10);
			set = 1;
			break;
		case 'p':
			pid = strtol(optarg, NULL, 10);
			break;
		}
	}

	switch (ioprio_class) {
		case IOPRIO_CLASS_NONE:
			ioprio_class = IOPRIO_CLASS_BE;
			break;
		case IOPRIO_CLASS_RT:
		case IOPRIO_CLASS_BE:
			break;
		case IOPRIO_CLASS_IDLE:
			ioprio = 7;
			break;
		default:
			printf("bad prio class %d\n", ioprio_class);
			return 1;
	}

	if (!set) {
		if (!pid && argv[optind])
			pid = strtol(argv[optind], NULL, 10);

		ioprio = ioprio_get(IOPRIO_WHO_PROCESS, pid);

		printf("pid=%d, %d\n", pid, ioprio);

		if (ioprio == -1)
			perror("ioprio_get");
		else {
			ioprio_class = ioprio >> IOPRIO_CLASS_SHIFT;
			ioprio = ioprio & 0xff;
			printf("%s: prio %d\n", to_prio[ioprio_class], ioprio);
		}
	} else {
		if (ioprio_set(IOPRIO_WHO_PROCESS, pid, ioprio | ioprio_class << IOPRIO_CLASS_SHIFT) == -1) {
			perror("ioprio_set");
			return 1;
		}

		if (argv[optind])
			execvp(argv[optind], &argv[optind]);
	}

	return 0;
  }


March 11 2005, Jens Axboe <jens.axboe@oracle.com>
