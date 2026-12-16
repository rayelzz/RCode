/* 页面只解析可信的工具输入。资源权限、大小和样式判断必须同时用于预览和发布。 */
#include "unit.h"
#include "base/util.h"
#include "core/mcp/html_source.h"
#include <string.h>
#ifndef _WIN32
#include <unistd.h>
#endif

void test_visual(void) {
    char dir[2048];
    if (!unit_tmpdir(dir,sizeof dir,"visual")) { CHECK(0); return; }
    char *doc=yc_printf("%s/example.html",dir),*icon=yc_printf("%s/example.svg",dir),*secret=yc_printf("%s/private",dir);
    const char *err=NULL;
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *missing=yyjson_mut_arr(d);
    const char *svg="<svg xmlns='http://www.w3.org/2000/svg' width='1' height='1'></svg>";
    char *input=yc_printf("<!doctype html><html><head><style>p{background:url('%s')}</style></head><body><img src=\"%s\"></body></html>",icon,icon);
    CHECK(yc_write_atomic(doc,input,strlen(input)));
    CHECK(!yc_html_prepare(NULL,doc,secret,false,d,missing,&err) && err);
    CHECK(!yc_html_prepare(input,NULL,secret,false,d,missing,&err) && err);
    char *out=yc_html_prepare(NULL,doc,secret,true,d,missing,&err);
    CHECK(out && !err && yyjson_mut_arr_size(missing)==2);
    free(out);
    CHECK(yc_write_atomic(icon,svg,strlen(svg)));
    missing=yyjson_mut_arr(d);
    out=yc_html_prepare(NULL,doc,secret,true,d,missing,&err);
    CHECK(out && !err && !strstr(out,icon) && strstr(out,"data:image/svg+xml;base64,") && !yyjson_mut_arr_size(missing));
    free(out);
    CHECK(!yc_html_prepare(NULL,doc,dir,true,d,missing,&err));
#ifndef _WIN32
    CHECK(yc_mkdirs(secret));
    char *private_doc=yc_printf("%s/private.html",secret),*link=yc_printf("%s/link.html",dir);
    CHECK(yc_write_atomic(private_doc,input,strlen(input)));
    CHECK(!symlink(private_doc,link));
    CHECK(!yc_html_prepare(NULL,link,secret,true,d,missing,&err));
    free(private_doc);free(link);
#endif
    const char *bad[]={"<style>b{height:80dvh}</style>","<main style='padding:2.5vmax'>","<STYLE>.x {min-height:calc(50SVB - 4px)}</STYLE>"};
    for (size_t i=0;i<sizeof bad/sizeof *bad;i++) CHECK(!yc_html_prepare(bad[i],NULL,dir,false,d,missing,&err) && err);
    out=yc_html_prepare("<style>/* 100vh */ b{background:url(data:image/png;base64,a0VHe=)}</style><p>100vh</p><script>let s='50vh'</script>",NULL,dir,false,d,missing,&err);
    CHECK(out && !err && strstr(out,"<p>100vh</p>"));
    free(out);
    CHECK(yc_html_chars("汉字🍎",3) && !yc_html_chars("汉字🍎",2));
    char *large=malloc(YC_PAGE_INLINE_CHARS+2);
    memset(large,'x',YC_PAGE_INLINE_CHARS+1);large[YC_PAGE_INLINE_CHARS+1]=0;
    CHECK(!yc_html_prepare(large,NULL,dir,false,d,missing,&err) && err);
    large[YC_PAGE_INLINE_CHARS]=0;
    out=yc_html_prepare(large,NULL,dir,false,d,missing,&err);
    CHECK(out && !err);
    free(out);free(large);
    free(doc);free(icon);free(secret);free(input);
    yyjson_mut_doc_free(d);
    unit_rmtree(dir);
}
