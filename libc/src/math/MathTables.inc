/// @brief Pieces of pi divided by two for argument reduction Part 1.
inline constexpr LD kPiO2P1 = 0xc90fdaa221000000p-63L;
/// @brief Pieces of pi divided by two for argument reduction Part 2.
inline constexpr LD kPiO2P2 = 0xd18469898c000000p-104L;
/// @brief Pieces of pi divided by two for argument reduction Part 3.
inline constexpr LD kPiO2P3 = 0xc51701b839000000p-144L;
/// @brief Pieces of pi divided by two for argument reduction Part 4.
inline constexpr LD kPiO2P4 = 0xa252049c1114cf98p-184L;
/// @brief Pieces of pi divided by two for argument reduction Part 5.
inline constexpr LD kPiO2P5 = 0xe804177d4c762736p-248L;
/// @brief High and low parts of pi Part 1.
inline constexpr LD kPiP1 = 0xc90fdaa22168c234p-62L;
/// @brief High and low parts of pi Part 2.
inline constexpr LD kPiP2 = 0xc4c6628b80dc1cd1p-126L;
/// @brief Two divided by pi Part 1.
inline constexpr LD kInvPiO2P1 = 0xa2f9836e4e441529p-64L;
/// @brief Two divided by pi Part 2.
inline constexpr LD kInvPiO2P2 = 0xfc2757d1f534ddc0p-128L;
/// @brief Pieces of the natural logarithm of two Part 1.
inline constexpr LD kLn2P1 = 0xb17217f7d1000000p-64L;
/// @brief Pieces of the natural logarithm of two Part 2.
inline constexpr LD kLn2P2 = 0xcf79abc9e3b39803p-104L;
/// @brief Pieces of the natural logarithm of two Part 3.
inline constexpr LD kLn2P3 = 0xf2f6af40f3432672p-168L;
/// @brief Base-2 logarithm of e Part 1.
inline constexpr LD kLog2eP1 = 0xb8aa3b295c17f0bbp-63L;
/// @brief Base-2 logarithm of e Part 2.
inline constexpr LD kLog2eP2 = 0xbe87fed0691d3e88p-127L;
/// @brief Base-2 logarithm of ten Part 1.
inline constexpr LD kLog2of10P1 = 0xd49a784bcd1b8afep-62L;
/// @brief Base-2 logarithm of ten Part 2.
inline constexpr LD kLog2of10P2 = 0x9257edfe9b5fb699p-127L;
/// @brief Base-10 logarithm of two Part 1.
inline constexpr LD kLog10of2P1 = 0x9a209a84fbcff798p-65L;
/// @brief Base-10 logarithm of two Part 2.
inline constexpr LD kLog10of2P2 = 0x8f8959ac0b7c9178p-129L;
/// @brief Reduction pieces of the base-10 logarithm of two Part 1.
inline constexpr LD kLog10of2Q1 = 0x9a209a84fb000000p-65L;
/// @brief Reduction pieces of the base-10 logarithm of two Part 2.
inline constexpr LD kLog10of2Q2 = 0xcff7988f8959ac0bp-105L;
/// @brief Reduction pieces of the base-10 logarithm of two Part 3.
inline constexpr LD kLog10of2Q3 = 0xf922f04d5a618a87p-170L;
/// @brief Natural logarithm of ten Part 1.
inline constexpr LD kLn10P1 = 0x935d8dddaaa8ac16p-62L;
/// @brief Natural logarithm of ten Part 2.
inline constexpr LD kLn10P2 = 0xea56d62b82d30a28p-126L;
/// @brief Two divided by square root of pi Part 1.
inline constexpr LD kTwoOverSqrtPiP1 = 0x906eba8214db688dp-63L;
/// @brief Two divided by square root of pi Part 2.
inline constexpr LD kTwoOverSqrtPiP2 = 0xe3a914fed7fd8688p-128L;
/// @brief Half the natural logarithm of two pi Part 1.
inline constexpr LD kHalfLn2PiP1 = 0xeb3f8e4325f5a534p-64L;
/// @brief Half the natural logarithm of two pi Part 2.
inline constexpr LD kHalfLn2PiP2 = 0x94bc900144192023p-128L;
/// @brief Square root of three Part 1.
inline constexpr LD kSqrt3P1 = 0xddb3d742c265539dp-63L;
/// @brief Square root of three Part 2.
inline constexpr LD kSqrt3P2 = 0x92ba16b83c5c1dc4p-127L;
/// @brief Euler-Mascheroni constant Part 1.
inline constexpr LD kEulerP1 = 0x93c467e37db0c7a4p-64L;
/// @brief Euler-Mascheroni constant Part 2.
inline constexpr LD kEulerP2 = 0xd1be3f810152cb56p-128L;
/// @brief Coefficients of the Stirling series for the log-gamma function.
inline constexpr LD kStirling[] = {
    0xaaaaaaaaaaaaaaaap-67L,
    -0xb60b60b60b60b60bp-72L,
    0xd00d00d00d00d00dp-74L,
    -0x9c09c09c09c09c09p-74L,
    0xdca8f158c7f91ab8p-74L,
    -0xfb5586ccc9e3e40fp-73L,
    0xd20d20d20d20d20dp-71L,
    -0xf21436587a9cbee1p-69L,
    0xb7f4b1c0f033ffd0p-66L,
    -0xb23b3808c0f9cf6dp-63L,
    0xd672219167002d3ap-60L,
    -0x9cd9292e6660d55bp-56L,
    0x8911a740da740da7p-52L,
    -0x8d0cc570e255bf59p-48L,
    0xa8d1044d3708d1c2p-44L,
    -0xe8844d8a169abbc4p-40L,
};
/// @brief Binary digits of two divided by pi in 32-bit words.
inline constexpr uint32_t kTwoOverPiBits[530] = {
    0xa2f9836eU, 0x4e441529U, 0xfc2757d1U, 0xf534ddc0U, 0xdb629599U, 0x3c439041U,
    0xfe5163abU, 0xdebbc561U, 0xb7246e3aU, 0x424dd2e0U, 0x06492eeaU, 0x09d1921cU,
    0xfe1deb1cU, 0xb129a73eU, 0xe88235f5U, 0x2ebb4484U, 0xe99c7026U, 0xb45f7e41U,
    0x3991d639U, 0x835339f4U, 0x9c845f8bU, 0xbdf9283bU, 0x1ff897ffU, 0xde05980fU,
    0xef2f118bU, 0x5a0a6d1fU, 0x6d367ecfU, 0x27cb09b7U, 0x4f463f66U, 0x9e5fea2dU,
    0x7527bac7U, 0xebe5f17bU, 0x3d0739f7U, 0x8a5292eaU, 0x6bfb5fb1U, 0x1f8d5d08U,
    0x56033046U, 0xfc7b6babU, 0xf0cfbc20U, 0x9af4361dU, 0xa9e39161U, 0x5ee61b08U,
    0x6599855fU, 0x14a06840U, 0x8dffd880U, 0x4d732731U, 0x06061556U, 0xca73a8c9U,
    0x60e27bc0U, 0x8c6b47c4U, 0x19c367cdU, 0xdce8092aU, 0x8359c476U, 0x8b961ca6U,
    0xddaf44d1U, 0x5719053eU, 0xa5ff0705U, 0x3f7e33e8U, 0x32c2de4fU, 0x98327dbbU,
    0xc33d26efU, 0x6b1e5ef8U, 0x9f3a1f35U, 0xcaf27f1dU, 0x87f12190U, 0x7c7c246aU,
    0xfa6ed577U, 0x2d30433bU, 0x15c614b5U, 0x9d19c3c2U, 0xc4ad414dU, 0x2c5d000cU,
    0x467d862dU, 0x71e39ac6U, 0x9b006233U, 0x7cd2b497U, 0xa7b4d555U, 0x37f63ed7U,
    0x1810a3fcU, 0x764d2a9dU, 0x64abd770U, 0xf87c6357U, 0xb07ae715U, 0x175649c0U,
    0xd9d63b38U, 0x84a7cb23U, 0x24778ad6U, 0x23545ab9U, 0x1f001b0aU, 0xf1dfce19U,
    0xff319f6aU, 0x1e666157U, 0x9947fbacU, 0xd87f7eb7U, 0x652289e8U, 0x3260bfe6U,
    0xcdc4ef09U, 0x366cd43fU, 0x5dd7de16U, 0xde3b5892U, 0x9bde2822U, 0xd2e88628U,
    0x4d58e232U, 0xcac616e3U, 0x08cb7de0U, 0x50c017a7U, 0x1df35be0U, 0x1834132eU,
    0x62128301U, 0x48835b8eU, 0xf57fb0adU, 0xf2e91e43U, 0x4a48d367U, 0x10d8ddaaU,
    0x425faeceU, 0x616aa428U, 0x0ab499d3U, 0xf2a6067fU, 0x775c83c2U, 0xa3883c61U,
    0x78738a5aU, 0x8cafbdd7U, 0x6f63a62dU, 0xcbbff4efU, 0x818d67c1U, 0x2645ca55U,
    0x36d9cad2U, 0xa8288d61U, 0xc277c912U, 0x1426049bU, 0x4612c459U, 0xc444c5c8U,
    0x91b24df3U, 0x1700ad43U, 0xd4e54929U, 0x10d5fdfcU, 0xbe00cc94U, 0x1eeece70U,
    0xf53e1380U, 0xf1ecc3e7U, 0xb328f8c7U, 0x9405933eU, 0x71c1b309U, 0x2ef3450bU,
    0x9c12887bU, 0x20ab9fb5U, 0x2ec29247U, 0x2f327b6dU, 0x550c90a7U, 0x721fe76bU,
    0x96cb314aU, 0x1679e279U, 0x4189dff4U, 0x9794e884U, 0xe6e29731U, 0x996bed88U,
    0x365f5f0eU, 0xfdbbb49aU, 0x486ca467U, 0x42727132U, 0x5d8db815U, 0x9f09e5bcU,
    0x25318d39U, 0x74f71c05U, 0x30010c0dU, 0x68084b58U, 0xee2c90aaU, 0x4702e774U,
    0x24d6bda6U, 0x7df77248U, 0x6eef169fU, 0xa6948ef6U, 0x91b45153U, 0xd1f20acfU,
    0x3398207eU, 0x4bf56863U, 0xb25f3eddU, 0x035d407fU, 0x89852952U, 0x55c06437U,
    0x10d86d32U, 0x4832754cU, 0x5bd4714eU, 0x6e5445c1U, 0x090b69f5U, 0x2ad56614U,
    0x9d072750U, 0x045ddb3bU, 0xb4c576eaU, 0x17f9877dU, 0x6b49ba27U, 0x1d296996U,
    0xacccc654U, 0x14ad6ae2U, 0x9089d988U, 0x50722cbeU, 0xa4049407U, 0x777030f3U,
    0x27fc00a8U, 0x71ea49c2U, 0x663de064U, 0x83dd9797U, 0x3fa3fd94U, 0x438c860dU,
    0xde41319dU, 0x39928c70U, 0xdde7b717U, 0x3bdf082bU, 0x3715a080U, 0x5c93805aU,
    0x921110d8U, 0xe80faf80U, 0x6c4bffdbU, 0x0f903876U, 0x185915a5U, 0x62bbcb61U,
    0xb989c7bdU, 0x401004f2U, 0xd2277549U, 0xf6b6ebbbU, 0x22dbaa14U, 0x0a2f2689U,
    0x76836433U, 0x3b091a94U, 0x0eaa3a51U, 0xc2a31daeU, 0xedaf1226U, 0x5c4dc26dU,
    0x9c7a2d97U, 0x56c0833fU, 0x03f6f009U, 0x8c402b99U, 0x316d07b4U, 0x3915200cU,
    0x5bc3d8c4U, 0x92f54badU, 0xc6a5ca4eU, 0xcd37a736U, 0xa9e69492U, 0xab6842ddU,
    0xde6319efU, 0x8c76528bU, 0x6837dbfcU, 0xaba1ae31U, 0x15dfa1aeU, 0x00dafb0cU,
    0x664d64b7U, 0x05ed3065U, 0x29bf5657U, 0x3aff47b9U, 0xf96af3beU, 0x75df9328U,
    0x3080abf6U, 0x8c6615cbU, 0x040622faU, 0x1de4d9a4U, 0xb33d8f1bU, 0x5709cd36U,
    0xe9424ea4U, 0xbe13b523U, 0x331aaaf0U, 0xa8654fa5U, 0xc1d20f3fU, 0x0bcd785bU,
    0x76f92304U, 0x8b7b7217U, 0x8953a6c6U, 0xe26e6f00U, 0xebef584aU, 0x9bb7dac4U,
    0xba66aacfU, 0xcf761d02U, 0xd12df1b1U, 0xc1998c77U, 0xadc3da48U, 0x86a05df7U,
    0xf480c62fU, 0xf0ac9aecU, 0xddbc5c3fU, 0x6dded01fU, 0xc790b6dbU, 0x2a3a25a3U,
    0x9aaf0093U, 0x53ad0457U, 0xb6b42d29U, 0x7e804ba7U, 0x07da0eaaU, 0x76a1597bU,
    0x2a12162dU, 0xb7dcfde5U, 0xfafedb89U, 0xfdbe896cU, 0x76e4fca9U, 0x0670803eU,
    0x156e85ffU, 0x87fd073eU, 0x28336761U, 0x86182aeaU, 0xbd4dafe7U, 0xb36e6d8fU,
    0x3967955bU, 0xbf3148d7U, 0x8416df30U, 0x432dc735U, 0x6125ce70U, 0xc9b8cb30U,
    0xfd6cbfa2U, 0x00a4e46cU, 0x05a0dd5aU, 0x476f21d2U, 0x1262845cU, 0xb9496170U,
    0xe0566b01U, 0x52993755U, 0x50b7d51eU, 0xc4f1335fU, 0x6e13e430U, 0x5da92e85U,
    0xc3b21d36U, 0x32a1a4b7U, 0x08d4b1eaU, 0x21f716e4U, 0x698f77ffU, 0x2780030cU,
    0x2d408da0U, 0xcd4f99a5U, 0x20d3a2b3U, 0x0a5d2f42U, 0xf9b4cbdaU, 0x11d0be7dU,
    0xc1db9bbdU, 0x17ab81a2U, 0xca5c6a08U, 0x17552e55U, 0x0027f014U, 0x7f8607e1U,
    0x640b148dU, 0x4196debeU, 0x872afddaU, 0xb6256b34U, 0x897bfef3U, 0x059ebfb9U,
    0x4f6a68a8U, 0x2a4a5ac4U, 0x4fbcf82dU, 0x985ad795U, 0xc7f48d4dU, 0x0da63a20U,
    0x5f57a4b1U, 0x3f149538U, 0x800120ccU, 0x86dd71b6U, 0xdec9f560U, 0xbf11654dU,
    0x6b0701acU, 0xb08cd0c0U, 0xb2485551U, 0x0efb1ec3U, 0x72953b06U, 0xa33540c0U,
    0x7bdc06ccU, 0x45e0fa29U, 0x4ec8cad6U, 0x41f3e8deU, 0x647cd864U, 0x9b31bed9U,
    0xc397a4d4U, 0x5877c5e3U, 0x6913daf0U, 0x3c3aba46U, 0x18465f75U, 0x55f5bdd2U,
    0xc6926e5dU, 0x2eaced44U, 0x0e423e1cU, 0x87c461e9U, 0xfd29f3d6U, 0xe7ca7c22U,
    0x35916fc5U, 0xe0088dd7U, 0xffe26a6eU, 0xc6fdb0c1U, 0x0893745dU, 0x7cb2ad6bU,
    0x9d6ecd7bU, 0x723e6a11U, 0xc6a9cff7U, 0xdf7329baU, 0xc9b55100U, 0xb70db2e2U,
    0x24ba7460U, 0x7de58ad8U, 0x742c150dU, 0x0c188194U, 0x667e1629U, 0x01767a9fU,
    0xbefdfdefU, 0x4556367eU, 0xd913d9ecU, 0xb9ba8bfcU, 0x97c427a8U, 0x31c36ef1U,
    0x36c59456U, 0xa8d8b5a8U, 0xb40ecccfU, 0x2d891234U, 0x576f8956U, 0x2ce3ce99U,
    0xb920d6aaU, 0x5e6b9c2aU, 0x3ecc5f11U, 0x4a0bfdfbU, 0xf4e16d3bU, 0x8e2c86e2U,
    0x84d4e9a9U, 0xb4fcd1eeU, 0xefc9352eU, 0x61392f44U, 0x2138c8d9U, 0x1b0afc81U,
    0x6a4afbd8U, 0x1c2f84b4U, 0x538c994eU, 0xcc2254dcU, 0x552ad6c6U, 0xc096190bU,
    0xb8701a64U, 0x9569605aU, 0x26ee523fU, 0x0f117f11U, 0xb5f4f5cbU, 0xfc2dbc34U,
    0xeebc34ccU, 0x5de8605eU, 0xdd9b8e67U, 0xef3392b8U, 0x17c99b58U, 0x61bc57e1U,
    0xc6835110U, 0x3ed84871U, 0xdddd1c2dU, 0xa118af46U, 0x2c21d7f3U, 0x59987ad9U,
    0xc0549efaU, 0x864ffc06U, 0x56ae79e5U, 0x36228922U, 0xad38dc93U, 0x67aae855U,
    0x3826829bU, 0xe7caa40dU, 0x51b13399U, 0x0ed7a948U, 0x0569f0b2U, 0x65a7887fU,
    0x974c8836U, 0xd1f9b392U, 0x214a827bU, 0x21cf98dcU, 0x9f405547U, 0xdc3a74e1U,
    0x42eb67dfU, 0x9dfe5fd4U, 0x5ea4677bU, 0x7aacbaa2U, 0xf6552388U, 0x2b55ba41U,
    0x086e5986U, 0x2a218347U, 0x39e6e389U, 0xd49ee540U, 0xfb49e956U, 0xffca0f1cU,
    0x8a59c52bU, 0xfa94c5c1U, 0xd3cfc50fU, 0xae5adb86U, 0xc5476243U, 0x853b8621U,
    0x94792c87U, 0x61107b4cU, 0x2a1a2c80U, 0x12bf4390U, 0x2688893cU, 0x78e4c4a8U,
    0x7bdbe5c2U, 0x3ac4eaf4U, 0x268a67f7U, 0xbf920d2bU, 0xa365b193U, 0x3d0b7cbdU,
    0xdc51a463U, 0xdd27dde1U, 0x6919949aU, 0x9529a828U, 0xce68b4edU, 0x09209f44U,
    0xca984e63U, 0x8270237cU, 0x7e32b90fU, 0x8ef5a7e7U, 0x561408f1U, 0x212a9db5U,
    0x4d7e6f51U, 0x19a5abf9U, 0xb5d6df82U, 0x61dd9602U, 0x36169f3aU, 0xc4a1a283U,
    0x6ded727aU, 0x8d39a9b8U, 0x825c326bU, 0x5b2746edU, 0x34007700U, 0xd255f4fcU,
    0x4d590180U, 0x71e0e13fU, 0x89b295f3U, 0x64a8f1aeU, 0xa74b38fcU, 0x4ceab2bbU,
    0x47270babU, 0xc3a734baU, 0x6052dd34U, 0xf8563aebU, 0x7e8a31bbU, 0x365895b7U,
    0x47f7a994U, 0xc3aad392U,
};
/// @brief Taylor coefficients of log-gamma around one: zeta(k) / k for k = 2 to 26.
inline constexpr LD kLgammaTaylor[] = {
    0xd28d3312983e9918p-64L,
    0xcd26aadf5596b7acp-65L,
    0x8a8991563ec241b5p-65L,
    0xd45ce0bd530a492ep-66L,
    0xada06588061830a5p-66L,
    0x9381d0ee751d72c6p-66L,
    0x80859b57c31cb745p-66L,
    0xe4033836abeda2adp-67L,
    0xcd00f1c2eafc7981p-67L,
    0xba461988a636b07ap-67L,
    0xaab56b1921de202bp-67L,
    0x9d8ecb8fe2cc261ap-67L,
    0x924b6fc19062fb9ep-67L,
    0x88899a3b73ff01dcp-67L,
    0x8000803266f59178p-67L,
    0xf0f16988f455e4e5p-68L,
    0xe38e71d105a0c482p-68L,
    0xd79450dab44502e8p-68L,
    0xccccd99a96add052p-68L,
    0xc30c36dbbdfdfadbp-68L,
    0xba2e8e8bbc6fc881p-68L,
    0xb216442c8db365dfp-68L,
    0xaaaaab5557ee6aa9p-68L,
    0xa3d70a8f5cfdbba0p-68L,
    0x9d89d8c4ec92f3e9p-68L,
};
