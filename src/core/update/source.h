/* 只随应用分发校验公钥。测试版和正式版不能相互更新。 */
#ifndef RCODE_UPDATE_SOURCE_H
#define RCODE_UPDATE_SOURCE_H
#define RCODE_FEED_ROOT "https://raw.githubusercontent.com/rayelzz/RCode/updates/"
#define RCODE_DEV_VERIFY_KEY "RWTKQYGtKO+KZvuj0iVa6lPgGD2BiCihRIHDNXlr6ET4deyGydvSQ9S1"
#define RCODE_STABLE_VERIFY_KEY "RWSOEcXiiZboRxZEvq4h3Xw8uY4LGSwwMyEGEgeiekh49EyagaKaj1Nq"

#ifdef RCODE_RELEASE
#define RCODE_FEED_URL RCODE_FEED_ROOT "stable.json"
#define RCODE_FEED_KEY RCODE_STABLE_VERIFY_KEY
#define RCODE_FEED_CHANNEL "stable"
#else
#define RCODE_FEED_URL RCODE_FEED_ROOT "dev.json"
#define RCODE_FEED_KEY RCODE_DEV_VERIFY_KEY
#define RCODE_FEED_CHANNEL "preview"
#endif
#endif
