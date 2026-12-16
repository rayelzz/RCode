#ifndef YC_CHAT_LANGUAGES_H
#define YC_CHAT_LANGUAGES_H
/* 对话翻译的语言清单，桌面和手机共用。 */
static const struct { const char *tag, *name; } TR_LANGS[] = {
    { "zh-CN", "简体中文" }, { "zh-TW", "繁體中文" }, { "en-US", "English" }, { "ja", "日本語" }, { "ko", "한국어" },
    { "fr", "Français" }, { "de", "Deutsch" }, { "es", "Español" }, { "pt", "Português" }, { "it", "Italiano" },
    { "ru", "Русский" }, { "vi", "Tiếng Việt" },
};

#endif
