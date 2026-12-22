/* 固定原版 WhisperKit 模型与 OpenAI 分词器版本，逐文件校验 SHA-256。 */
#define WHISPER_REV "0f63a7800b00dd0226abd051b906c246e1907482"
static const whisper_file medium_files[]={
    {"AudioEncoder.mlmodelc/analytics/coremldata.bin",243,"1ac17e8f029504f6ecb645f539e039e650428b135cbed2d4234a4e65fde271d5"},
    {"AudioEncoder.mlmodelc/coremldata.bin",347,"d875fd7e0a389117711940fc2052b29dc4ed0fd07813265a13cb041ae068f805"},
    {"AudioEncoder.mlmodelc/metadata.json",1799,"0ae579eda748a315d8fa9efb81c3c3de2747441d83581f1c571384148b5ac810"},
    {"AudioEncoder.mlmodelc/model.mil",396719,"cc283d26dcb5b6e873ab17fa761fb14cb9f240e94fe8a21ae94ce6e33282fc3b"},
    {"AudioEncoder.mlmodelc/weights/weight.bin",614460544,"577c78ed7e0ae71f9ed6fdb063dc74a0f4c0c44d04118111650458973f7ddae6"},
    {"MelSpectrogram.mlmodelc/analytics/coremldata.bin",243,"847173d00b238eb63f0d3dab36dc52b7a3fd1d4b31e95d4093975fada8fde2cd"},
    {"MelSpectrogram.mlmodelc/coremldata.bin",328,"ebbb4bf9699f7d65018645e168ecedf47541eee154800f9e9766f1ac90746416"},
    {"MelSpectrogram.mlmodelc/metadata.json",1878,"ae5fb57757692926faa57f89f2345c8d1efe20b73ac9df535bde195522e3b248"},
    {"MelSpectrogram.mlmodelc/model.mil",10132,"646b86a0fa5a89c95b0de55f696751047f18b040fbc183a19c343da8d9d8838b"},
    {"MelSpectrogram.mlmodelc/weights/weight.bin",354080,"801024dbc7a89c677be1f8b285de3409e35f7d1786c9c8d9d0d6842ac57a1c83"},
    {"TextDecoder.mlmodelc/analytics/coremldata.bin",243,"c314ca0a7738acc7ac9f4c04da834cf46972c697bd1a6c5413c18e9d278a3c81"},
    {"TextDecoder.mlmodelc/coremldata.bin",637,"aed3dffd67cc0be59aa28a552d8963cb27ec29d60996ede9fc74162fa09af0a4"},
    {"TextDecoder.mlmodelc/metadata.json",4800,"acc50d3b46186a8ad076b51fc0a1094dedc85bc9fdbb1c23f223f90845a81b9a"},
    {"TextDecoder.mlmodelc/model.mil",707858,"1f4da05ff4415307adb526829834c66d3ddc2c3abe112bfbddbfc0404d50f55a"},
    {"TextDecoder.mlmodelc/weights/weight.bin",913428274,"283878d285cb0e557eeb1c6a1524eb5fd33cae2c289a114bc9e72ca76c0bfc75"},
    {"tokenizer.json",2480466,"27fc476bfe7f17299480be2273fc0608e4d5a99aba2ab5dec5374b4482d1a566"},
    {"tokenizer_config.json",282683,"2a4c4281cf9f51ac6ccc406fdc711a087afe6530f671fa7b80953edc498275ce"},
    {NULL,0,NULL}
};
#define MEDIUM_TOKENIZER_REV "abdf7c39ab9d0397620ccaea8974cc764cd0953e"
static const whisper_file large_files[]={
    {"AudioEncoder.mlmodelc/analytics/coremldata.bin",243,"195e35e9fbaa218cd59eca69988a2165245e5bfccc4a5d9776847e8955d1625a"},
    {"AudioEncoder.mlmodelc/coremldata.bin",348,"273d6cd004f95763e9d03e5d36622f11038819a81b9eafed64b1d95444e04f62"},
    {"AudioEncoder.mlmodelc/metadata.json",1826,"db0d80a1046e03e211928cd2918d5e5924947f4ecbcee5232b125f0f59757fbc"},
    {"AudioEncoder.mlmodelc/model.mil",581035,"3e7737df445ef8fc13238970e3e518c0c6455bcadb6371df2ede1f22dcb8a8e0"},
    {"AudioEncoder.mlmodelc/model.mlmodel",408667,"bf0987c0d8c3fe180877b12ba5b4ac1d890e011f2103926e53186089feced575"},
    {"AudioEncoder.mlmodelc/weights/weight.bin",1273974400,"eb07bab32dcd62ce653b5b288bd6c27bdc5a538be309f242e33ed05e1cb53457"},
    {"MelSpectrogram.mlmodelc/analytics/coremldata.bin",243,"091a361134891f94e613562771beea0d93a9aefbc6984ba86c60f856e07a508f"},
    {"MelSpectrogram.mlmodelc/coremldata.bin",329,"f3c5778c86d6fbc6a9817a56dbcac05a946a4d95c77f6db8355572f3be9e9a68"},
    {"MelSpectrogram.mlmodelc/metadata.json",1850,"1a94f4dfaec25549cbb386fe59b68c67a7a5af4a1c672a5998e5a84b9111135b"},
    {"MelSpectrogram.mlmodelc/model.mil",10187,"17977ed2332430c6cc4c1da2516f2cd4deb662d65ae38d72725ab157f32d4949"},
    {"MelSpectrogram.mlmodelc/weights/weight.bin",373376,"97a66b915cd3fc97dcba6806d92381e1a56024b8f68c1a1cd370d4c92505fe87"},
    {"TextDecoder.mlmodelc/analytics/coremldata.bin",243,"7c151c6259c279aa7922d60e82c7851bbad1df10018b1cebc566aa6c2aee5e0f"},
    {"TextDecoder.mlmodelc/coremldata.bin",637,"f41a7939b47f7cf127aa69dfd8c552a141dc773b936bf8621aeffcd201fb9e30"},
    {"TextDecoder.mlmodelc/metadata.json",4770,"de900a968f7640e9775c28268e348a0bc6559a4a92defae07d91e7effa838246"},
    {"TextDecoder.mlmodelc/model.mil",1010477,"f8273cbf61aac4a43118a9090fc4d580678ea04abda473b4cb9dda2647d25c27"},
    {"TextDecoder.mlmodelc/model.mlmodel",745579,"680d8dfb7c7d8f1f852071ac7bdc96e55c696d0b822e70861045efb426b0a27b"},
    {"TextDecoder.mlmodelc/weights/weight.bin",1813201716,"680f398925225a313c62da0221aa0a58c9f1bffac5c36f20c449a70a7c9b1e55"},
    {"tokenizer.json",2480617,"6d8cbd7cd0d8d5815e478dac67b85a26bbe77c1f5e0c6d76d1ce2abc0e5f21ca"},
    {"tokenizer_config.json",282843,"844b642c73a91359722f47b35705f7174686df33d252695d8572cf9ac03a6389"},
    {NULL,0,NULL}
};
#define LARGE_TOKENIZER_REV "06f233fe06e710322aca913c1bc4249a0d71fce1"
