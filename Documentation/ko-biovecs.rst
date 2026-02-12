======================================
불변 biovecs와 biovec 반복자
======================================

Kent Overstreet <kmo@daterainc.com>

3.13부터 bio가 제출된 후에는 biovecs를 수정해서는 안 됩니다. 대신 biovec의
범위를 나타내는 새로운 struct bvec_iter가 있습니다 - bio가 완료되면 biovec이
아니라 반복자가 수정됩니다.

더 구체적으로, bio를 부분적으로 완료해야 하는 이전 코드는 bi_sector와 bi_size를
업데이트하고 다음 biovec으로 bi_idx를 진행했습니다. biovec 도중에 끝나면 bv_offset을
증가시키고 해당 biovec에서 완료된 바이트 수만큼 bv_len을 감소시켰습니다.

새로운 방식에서는 bio를 부분적으로 완료하기 위해 변경되어야 하는 모든 것이 struct
bvec_iter로 분리됩니다: bi_sector, bi_size 및 bi_idx가 그곳으로 이동했습니다.
bv_offset과 bv_len을 수정하는 대신 struct bvec_iter에는 현재 bvec에서 완료된 바이트
수를 나타내는 bi_bvec_done이 있습니다.

지저분한 세부 사항을 숨기기 위한 많은 새로운 헬퍼 매크로가 있습니다 - 특히 일반
코드가 bi_bvec_done을 처리할 필요가 없도록 부분적으로 완료된 biovecs의 환상을
제시합니다.

 * 드라이버 코드는 더 이상 biovecs를 직접 참조해서는 안 됩니다. 이제 원시 biovecs에서
   구성되지만 bi_bvec_done과 bi_size를 고려한 리터럴 struct biovecs를 반환하는
   bio_iovec() 및 bio_iter_iovec() 매크로가 있습니다.

   bio_for_each_segment()는 정수(bi_idx에 해당) 대신 bvec_iter 인수를 받도록
   업데이트되었습니다. 많은 코드에서 변환은 bio_for_each_segment()의 인수 유형을
   변경하기만 하면 되었습니다.

 * bvec_iter를 진행하는 것은 bio_advance_iter()로 수행됩니다. bio_advance()는
   bio->bi_iter에서 작동하는 bio_advance_iter()의 래퍼이며 있는 경우 bio 무결성의
   iter도 진행합니다.

   더 낮은 수준의 진행 함수 - bvec_iter_advance()가 있습니다 - 이는 bio가 아닌
   biovec에 대한 포인터를 받습니다. 이것은 bio 무결성 코드에서 사용됩니다.

5.12부터 bv_len이 0인 bvec 세그먼트는 지원되지 않습니다.

이게 뭘 얻는 거죠?
=======================

실제 반복자를 갖고 biovecs를 불변으로 만드는 것은 여러 가지 장점이 있습니다:

 * 이전에는 정확히 한 번에 하나의 bvec를 처리하지 않을 때 bio를 반복하는 것이 매우
   어색했습니다 - 예를 들어 한 bio의 내용을 다른 bio로 복사하는 block/bio.c의
   bio_copy_data()가 있습니다. biovecs가 반드시 같은 크기가 아니기 때문에 이전
   코드는 까다롭게 복잡했습니다 - 두 개의 다른 bio를 동시에 걸어야 했고 각각에
   대해 bi_idx와 현재 biovec으로의 오프셋을 모두 유지해야 했습니다.

   새 코드는 훨씬 더 간단합니다 - 한번 보세요. 이러한 종류의 패턴은 많은 곳에서
   나타납니다. 많은 드라이버가 이전에 본질적으로 bvec 반복자를 오픈 코딩했으며
   공통 구현을 갖는 것이 많은 코드를 상당히 단순화합니다.

 * 이전에는 bio가 완료된 후 biovec를 사용해야 할 수 있는 모든 코드(아마도 데이터를
   다른 곳에 복사하거나 오류가 있는 경우 다른 곳에 다시 제출하기 위해)가 전체 bvec
   배열을 저장해야 했습니다 - 다시 말하지만, 이것은 상당히 많은 곳에서 수행되고
   있었습니다.

 * Biovecs는 여러 bio 간에 공유될 수 있습니다 - bvec iter는 biovecs 중간에서 시작하고
   끝나는 기존 biovec의 임의의 범위를 나타낼 수 있습니다. 이것이 임의의 bio를
   효율적으로 분할할 수 있게 하는 것입니다. 이것은 우리가 bio의 끝에 도달했는지
   결정하기 위해 bi_vcnt가 아닌 bi_size _만_ 사용한다는 것을 의미합니다 - 그리고
   bio_iovec() 매크로는 biovecs를 구성할 때 bi_size를 고려합니다.

 * bio를 분할하는 것이 이제 훨씬 간단해졌습니다. 이전 bio_split()은 단일 bvec 이상의
   bio에서도 작동하지 않았습니다! 이제 우리는 임의의 크기 bio를 효율적으로 분할할
   수 있습니다 - 새 bio가 이전 bio의 biovec를 공유할 수 있기 때문입니다.

   원래 bio가 먼저 완료되는 경우를 대비하여 분할 bio가 여전히 사용하는 동안 biovec가
   해제되지 않도록 주의해야 합니다. bio를 분할할 때 bio_chain()을 사용하면 도움이
   됩니다.

 * 부분적으로 완료된 bio를 제출하는 것은 이제 완벽하게 괜찮습니다 - 이것은 스태킹
   블록 드라이버와 다양한 코드(예: md 및 bcache)에서 가끔 발생하며 이를 위한 몇
   가지 못생긴 해결 방법이 있었습니다.

   부분적으로 완료된 bio를 제출하는 것은 _대부분의_ 장치에서 잘 작동했지만 원시
   bvec 배열에 액세스하는 것이 표준이었기 때문에 모든 드라이버가 bi_idx를 존중하지는
   않았고 그것들은 깨질 것입니다. 이제 모든 드라이버는 bvec 반복자를 _거쳐야 하고_
   - 그것들이 그렇게 하도록 감사를 받았기 때문에 - 부분적으로 완료된 bio를 제출하는
   것은 완벽하게 괜찮습니다.

기타 영향:
===================

 * bi_idx의 거의 모든 사용은 이제 잘못되었으며 제거되었습니다. 대신 이전에 bi_idx를
   사용했던 곳에서 이제 bvec_iter를 사용할 것입니다. 아마도 헬퍼 매크로 중 하나에
   전달할 것입니다.

   즉, bio_iovec_idx()(또는 bio->bi_iovec[bio->bi_idx])를 사용하는 대신 이제
   bvec_iter를 받아 리터럴 struct bio_vec를 반환하는 bio_iter_iovec()를 사용합니다
   - 원시 biovec에서 즉석에서 구성되지만 bi_bvec_done(및 bi_size)을 고려합니다.

 * bi_vcnt는 드라이버 코드가 신뢰하거나 의존할 수 없습니다 - 즉, 실제로 bio를 소유하지
   않는 것은 무엇이든. 이유는 두 가지입니다. 첫째, 더 이상 bio를 반복하는 데 실제로
   필요하지 않습니다 - bi_size만 사용합니다. 둘째, bio를 복제하고 원본 bio의 biovec의
   (일부분)을 재사용할 때 새 bio에 대한 bi_vcnt를 계산하려면 새 bio의 모든 biovecs를
   반복해야 합니다 - 필요하지 않기 때문에 어리석습니다.

   따라서 bi_vcnt를 더 이상 사용하지 마십시오.

 * 현재 인터페이스는 블록 계층이 필요에 따라 bio를 분할할 수 있게 하므로 특히 스택
   드라이버에서 많은 복잡성을 제거할 수 있습니다. bio를 생성하는 코드는 편리한 크기의
   bio를 만들 수 있고 더 중요하게는 스택 드라이버가 자체 bio 크기 제한과 기본 장치의
   제한을 모두 처리할 필요가 없습니다. 따라서 개별 블록 드라이버에 대해 ->merge_bvec_fn()
   콜백을 정의할 필요가 없습니다.

헬퍼 사용법:
=================

* 이름에 `_all` 접미사가 있는 다음 헬퍼는 BIO_CLONED가 아닌 bio에서만 사용할 수
  있습니다. 일반적으로 파일 시스템 코드에서 사용됩니다. 드라이버가 도달하기 전에
  bio가 분할되었을 수 있으므로 드라이버는 사용해서는 안 됩니다.

::

	bio_for_each_segment_all()
	bio_for_each_bvec_all()
	bio_first_bvec_all()
	bio_first_page_all()
	bio_first_folio_all()
	bio_last_bvec_all()

* 다음 헬퍼는 단일 페이지 세그먼트를 반복합니다. 전달된 'struct bio_vec'에는 반복
  중에 단일 페이지 IO 벡터가 포함됩니다::

	bio_for_each_segment()
	bio_for_each_segment_all()

* 다음 헬퍼는 다중 페이지 bvec를 반복합니다. 전달된 'struct bio_vec'에는 반복 중에
  다중 페이지 IO 벡터가 포함됩니다::

	bio_for_each_bvec()
	bio_for_each_bvec_all()
	rq_for_each_bvec()
