/*
 * TLS and HTTP through Android's Java stack, called with JNI from the job thread.
 *
 * Java is used on purpose: it checks certificates against the phone's trusted CAs (including
 * ones the user installed) the same way every app does, so "trusted" here means what it means
 * to the phone. SDL_AndroidGetJNIEnv() attaches the job thread to the Java VM; the classes are
 * all part of Android, so FindClass() finds them from a native thread.
 */
#include <SDL.h>

#include "tracer.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#ifdef __ANDROID__
#include <jni.h>

/* An exception becomes a red line with its message; returns true if there was one. */
static bool failed(JNIEnv *env, const char *what)
{
    if (!(*env)->ExceptionCheck(env)) return false;
    jthrowable error = (*env)->ExceptionOccurred(env);
    (*env)->ExceptionClear(env);
    jclass throwable = (*env)->FindClass(env, "java/lang/Throwable");
    jstring text = (jstring)(*env)->CallObjectMethod(env, error, (*env)->GetMethodID(env, throwable, "toString", "()Ljava/lang/String;"));
    const char *message = text != NULL ? (*env)->GetStringUTFChars(env, text, NULL) : NULL;
    out_line(OUT_BAD, "%s: %s", what, message != NULL ? message : "failed");
    if (message != NULL) (*env)->ReleaseStringUTFChars(env, text, message);
    (*env)->ExceptionClear(env);
    return true;
}

/* A Java string as C text in out. */
static const char *text_of(JNIEnv *env, jobject string, char *out, size_t size)
{
    out[0] = '\0';
    if (string == NULL) return out;
    const char *chars = (*env)->GetStringUTFChars(env, (jstring)string, NULL);
    if (chars != NULL) {
        snprintf(out, size, "%s", chars);
        (*env)->ReleaseStringUTFChars(env, (jstring)string, chars);
    }
    return out;
}

static jobject call_object(JNIEnv *env, jobject target, const char *name, const char *signature)
{
    jclass type = (*env)->GetObjectClass(env, target);
    jmethodID method = (*env)->GetMethodID(env, type, name, signature);
    return method != NULL ? (*env)->CallObjectMethod(env, target, method) : NULL;
}

static const char *string_call(JNIEnv *env, jobject target, const char *name, char *out, size_t size)
{
    return text_of(env, call_object(env, target, name, "()Ljava/lang/String;"), out, size);
}

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}

static void format_date(int64_t ms, char *out, size_t size)
{
    time_t seconds = (time_t)(ms / 1000);
    struct tm utc;
    gmtime_r(&seconds, &utc);
    strftime(out, size, "%Y-%m-%d %H:%M UTC", &utc);
}

/* The CN of an RFC 2253 name, or the whole name. */
static void common_name(const char *dn, char *out, size_t size)
{
    const char *cn = strstr(dn, "CN=");
    if (cn != NULL && (cn == dn || cn[-1] == ',')) {
        size_t n = strcspn(cn + 3, ",");
        snprintf(out, size, "%.*s", (int)n, cn + 3);
    } else {
        snprintf(out, size, "%s", dn);
    }
}

static void describe_certificate(JNIEnv *env, jobject certificate, int index, bool leaf)
{
    char subject[512], issuer[512], name[256], text[256];
    jobject principal = call_object(env, certificate, "getSubjectX500Principal", "()Ljavax/security/auth/x500/X500Principal;");
    string_call(env, principal, "getName", subject, sizeof subject);
    principal = call_object(env, certificate, "getIssuerX500Principal", "()Ljavax/security/auth/x500/X500Principal;");
    string_call(env, principal, "getName", issuer, sizeof issuer);
    common_name(subject, name, sizeof name);
    out_line(OUT_TITLE, "#%d %s", index, name);
    out_line(OUT_DIM, "   subject  %s", subject);
    out_line(OUT_DIM, "   issuer   %s", issuer);

    jclass date = (*env)->FindClass(env, "java/util/Date");
    jmethodID get_time = (*env)->GetMethodID(env, date, "getTime", "()J");
    int64_t not_before = (*env)->CallLongMethod(env, call_object(env, certificate, "getNotBefore", "()Ljava/util/Date;"), get_time);
    int64_t not_after = (*env)->CallLongMethod(env, call_object(env, certificate, "getNotAfter", "()Ljava/util/Date;"), get_time);
    char from[40], until[40];
    format_date(not_before, from, sizeof from);
    format_date(not_after, until, sizeof until);
    double days = ((double)not_after / 1000 - (double)time(NULL)) / 86400;
    out_line(days < 0 ? OUT_BAD : days < 21 ? OUT_WARN : OUT_TEXT, "   valid    %s .. %s (%s%.0f days)", from, until, days < 0 ? "expired " : "", days < 0 ? -days : days);

    char algorithm[64], key[64];
    string_call(env, certificate, "getSigAlgName", algorithm, sizeof algorithm);
    string_call(env, call_object(env, certificate, "getPublicKey", "()Ljava/security/PublicKey;"), "getAlgorithm", key, sizeof key);
    jobject serial = call_object(env, certificate, "getSerialNumber", "()Ljava/math/BigInteger;");
    jclass big = (*env)->FindClass(env, "java/math/BigInteger");
    jstring serial_hex = (jstring)(*env)->CallObjectMethod(env, serial, (*env)->GetMethodID(env, big, "toString", "(I)Ljava/lang/String;"), 16);
    out_line(OUT_DIM, "   key %s, signed with %s, serial %s", key, algorithm, text_of(env, serial_hex, text, sizeof text));

    /* SHA-256 of the DER encoding, as certificate pinning and crt.sh use it. */
    jclass digest_class = (*env)->FindClass(env, "java/security/MessageDigest");
    jobject digest = (*env)->CallStaticObjectMethod(env, digest_class, (*env)->GetStaticMethodID(env, digest_class, "getInstance", "(Ljava/lang/String;)Ljava/security/MessageDigest;"),
                                                    (*env)->NewStringUTF(env, "SHA-256"));
    jbyteArray der = (jbyteArray)call_object(env, certificate, "getEncoded", "()[B");
    if (digest != NULL && der != NULL) {
        jbyteArray hash = (jbyteArray)(*env)->CallObjectMethod(env, digest, (*env)->GetMethodID(env, digest_class, "digest", "([B)[B"), der);
        jbyte bytes[32];
        (*env)->GetByteArrayRegion(env, hash, 0, 32, bytes);
        char hex[100];
        for (int i = 0; i < 32; i++) snprintf(hex + i * 3, 4, "%02X%s", (unsigned char)bytes[i], i < 31 ? ":" : "");
        out_line(OUT_DIM, "   sha256   %s", hex);
    }
    if (!leaf) return;
    /* Subject alternative names: the host names (2) and addresses (7) it is valid for. */
    jobject names = call_object(env, certificate, "getSubjectAlternativeNames", "()Ljava/util/Collection;");
    if (names == NULL || (*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        return;
    }
    jobjectArray entries = (jobjectArray)call_object(env, names, "toArray", "()[Ljava/lang/Object;");
    jsize count = entries != NULL ? (*env)->GetArrayLength(env, entries) : 0;
    char line[600] = "";
    size_t used = 0;
    jclass list = (*env)->FindClass(env, "java/util/List");
    jmethodID get = (*env)->GetMethodID(env, list, "get", "(I)Ljava/lang/Object;");
    for (jsize i = 0; i < count && i < 40; i++) {
        jobject entry = (*env)->GetObjectArrayElement(env, entries, i);
        jobject value = (*env)->CallObjectMethod(env, entry, get, 1);
        char item[256];
        string_call(env, value, "toString", item, sizeof item);
        used += (size_t)snprintf(line + used, sizeof line - used, "%s%s", used ? ", " : "", item);
        if (used >= sizeof line - 1) break;
        (*env)->DeleteLocalRef(env, entry);
        (*env)->DeleteLocalRef(env, value);
    }
    if (count > 0) out_line(OUT_ACCENT, "   names    %s%s", line, count > 40 ? ", ..." : "");
}

void run_tls(const char *host, int port)
{
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    if (env == NULL || (*env)->PushLocalFrame(env, 256) != 0) return;
    out_line(OUT_TITLE, "TLS to %s:%d", host, port);
    double start = now_ms();
    /* A plain socket first, for a connect timeout; then TLS on top of it with the host name (SNI). */
    jclass socket_class = (*env)->FindClass(env, "java/net/Socket");
    jobject plain = (*env)->NewObject(env, socket_class, (*env)->GetMethodID(env, socket_class, "<init>", "()V"));
    jclass address_class = (*env)->FindClass(env, "java/net/InetSocketAddress");
    jstring jhost = (*env)->NewStringUTF(env, host);
    jobject address = (*env)->NewObject(env, address_class, (*env)->GetMethodID(env, address_class, "<init>", "(Ljava/lang/String;I)V"), jhost, port);
    (*env)->CallVoidMethod(env, plain, (*env)->GetMethodID(env, socket_class, "connect", "(Ljava/net/SocketAddress;I)V"), address, 8000);
    if (failed(env, "connect")) goto done;
    (*env)->CallVoidMethod(env, plain, (*env)->GetMethodID(env, socket_class, "setSoTimeout", "(I)V"), 8000);
    double connected = now_ms();
    jclass factory_class = (*env)->FindClass(env, "javax/net/ssl/SSLSocketFactory");
    jobject factory = (*env)->CallStaticObjectMethod(env, factory_class, (*env)->GetStaticMethodID(env, factory_class, "getDefault", "()Ljavax/net/SocketFactory;"));
    jobject tls = (*env)->CallObjectMethod(env, factory, (*env)->GetMethodID(env, factory_class, "createSocket", "(Ljava/net/Socket;Ljava/lang/String;IZ)Ljava/net/Socket;"),
                                           plain, jhost, port, JNI_TRUE);
    if (failed(env, "TLS")) goto close_plain;
    jclass tls_class = (*env)->FindClass(env, "javax/net/ssl/SSLSocket");
    (*env)->CallVoidMethod(env, tls, (*env)->GetMethodID(env, tls_class, "startHandshake", "()V"));
    if (failed(env, "handshake")) {
        out_line(OUT_DIM, "A handshake fails when the chain does not lead to a CA this phone trusts, the name does not match, or the server only speaks old TLS.");
        goto close_tls;
    }
    double handshake = now_ms();
    jobject session = call_object(env, tls, "getSession", "()Ljavax/net/ssl/SSLSession;");
    char protocol[32], cipher[96];
    string_call(env, session, "getProtocol", protocol, sizeof protocol);
    string_call(env, session, "getCipherSuite", cipher, sizeof cipher);
    out_line(OUT_GOOD, "%s, %s", protocol, cipher);
    out_line(OUT_DIM, "connect %.0f ms, handshake %.0f ms", connected - start, handshake - connected);
    jclass https = (*env)->FindClass(env, "javax/net/ssl/HttpsURLConnection");
    jobject verifier = (*env)->CallStaticObjectMethod(env, https, (*env)->GetStaticMethodID(env, https, "getDefaultHostnameVerifier", "()Ljavax/net/ssl/HostnameVerifier;"));
    jclass verifier_class = (*env)->FindClass(env, "javax/net/ssl/HostnameVerifier");
    jboolean matches = (*env)->CallBooleanMethod(env, verifier, (*env)->GetMethodID(env, verifier_class, "verify", "(Ljava/lang/String;Ljavax/net/ssl/SSLSession;)Z"), jhost, session);
    if (!failed(env, "hostname check")) out_line(matches ? OUT_GOOD : OUT_BAD, matches ? "Trusted chain, and the certificate is valid for %s" : "The certificate is NOT valid for %s", host);
    jobjectArray chain = (jobjectArray)call_object(env, session, "getPeerCertificates", "()[Ljava/security/cert/Certificate;");
    if (failed(env, "certificates") || chain == NULL) goto close_tls;
    jsize count = (*env)->GetArrayLength(env, chain);
    out_line(OUT_TITLE, "Certificate chain sent by the server (%d):", (int)count);
    for (jsize i = 0; i < count && !job_cancelled(); i++) {
        (*env)->PushLocalFrame(env, 128);
        describe_certificate(env, (*env)->GetObjectArrayElement(env, chain, i), (int)i, i == 0);
        failed(env, "certificate");
        (*env)->PopLocalFrame(env, NULL);
    }
close_tls:
    (*env)->CallVoidMethod(env, tls, (*env)->GetMethodID(env, tls_class, "close", "()V"));
    (*env)->ExceptionClear(env);
close_plain:
    (*env)->CallVoidMethod(env, plain, (*env)->GetMethodID(env, socket_class, "close", "()V"));
    (*env)->ExceptionClear(env);
done:
    (*env)->PopLocalFrame(env, NULL);
}

void run_http(const char *start_url)
{
    JNIEnv *env = (JNIEnv *)SDL_AndroidGetJNIEnv();
    if (env == NULL) return;
    static const char *const security[] = { "strict-transport-security", "content-security-policy", "x-content-type-options",
                                            "x-frame-options", "referrer-policy", "permissions-policy" };
    char url[1024];
    snprintf(url, sizeof url, "%s", start_url);
    jclass url_class = (*env)->FindClass(env, "java/net/URL");
    jclass connection_class = (*env)->FindClass(env, "java/net/HttpURLConnection");
    for (int hop = 0; hop < 6 && !job_cancelled(); hop++) {
        if ((*env)->PushLocalFrame(env, 256) != 0) return;
        out_line(OUT_TITLE, "%sGET %s", hop ? "-> " : "", url);
        jobject u = (*env)->NewObject(env, url_class, (*env)->GetMethodID(env, url_class, "<init>", "(Ljava/lang/String;)V"), (*env)->NewStringUTF(env, url));
        if (failed(env, "URL")) {
            (*env)->PopLocalFrame(env, NULL);
            return;
        }
        jobject c = call_object(env, u, "openConnection", "()Ljava/net/URLConnection;");
        if (failed(env, "open")) {
            (*env)->PopLocalFrame(env, NULL);
            return;
        }
        (*env)->CallVoidMethod(env, c, (*env)->GetMethodID(env, connection_class, "setInstanceFollowRedirects", "(Z)V"), JNI_FALSE);
        (*env)->CallVoidMethod(env, c, (*env)->GetMethodID(env, connection_class, "setConnectTimeout", "(I)V"), 8000);
        (*env)->CallVoidMethod(env, c, (*env)->GetMethodID(env, connection_class, "setReadTimeout", "(I)V"), 8000);
        jmethodID set_property = (*env)->GetMethodID(env, connection_class, "setRequestProperty", "(Ljava/lang/String;Ljava/lang/String;)V");
        (*env)->CallVoidMethod(env, c, set_property, (*env)->NewStringUTF(env, "User-Agent"), (*env)->NewStringUTF(env, "Tracer (NativeForge example)"));
        (*env)->CallVoidMethod(env, c, set_property, (*env)->NewStringUTF(env, "Accept-Encoding"), (*env)->NewStringUTF(env, "identity"));
        double start = now_ms();
        jint code = (*env)->CallIntMethod(env, c, (*env)->GetMethodID(env, connection_class, "getResponseCode", "()I"));
        if (failed(env, "request")) {
            (*env)->PopLocalFrame(env, NULL);
            return;
        }
        double ms = now_ms() - start;
        char message[128], key[128], value[768], location[1024] = "";
        string_call(env, c, "getResponseMessage", message, sizeof message);
        out_line(code < 300 ? OUT_GOOD : code < 400 ? OUT_ACCENT : OUT_BAD, "HTTP %d %s  (%.0f ms to the headers)", (int)code, message, ms);
        jmethodID key_at = (*env)->GetMethodID(env, connection_class, "getHeaderFieldKey", "(I)Ljava/lang/String;");
        jmethodID value_at = (*env)->GetMethodID(env, connection_class, "getHeaderField", "(I)Ljava/lang/String;");
        bool seen[sizeof security / sizeof security[0]] = { false };
        for (jint i = 1; i < 200; i++) {
            jobject k = (*env)->CallObjectMethod(env, c, key_at, i);
            jobject v = (*env)->CallObjectMethod(env, c, value_at, i);
            if (k == NULL && v == NULL) break;
            text_of(env, k, key, sizeof key);
            text_of(env, v, value, sizeof value);
            bool secure = false;
            for (size_t s = 0; s < sizeof security / sizeof security[0]; s++)
                if (SDL_strcasecmp(key, security[s]) == 0) secure = seen[s] = true;
            /* Android adds its own X-Android-* bookkeeping headers: not from the server. */
            if (SDL_strncasecmp(key, "X-Android-", 10) != 0) out_line(secure ? OUT_GOOD : OUT_TEXT, "%s: %s", key, value);
            if (SDL_strcasecmp(key, "location") == 0) snprintf(location, sizeof location, "%s", value);
            (*env)->DeleteLocalRef(env, k);
            (*env)->DeleteLocalRef(env, v);
        }
        (*env)->CallVoidMethod(env, c, (*env)->GetMethodID(env, connection_class, "disconnect", "()V"));
        (*env)->ExceptionClear(env);
        if (code >= 300 && code < 400 && location[0] != '\0') {
            /* Relative locations are resolved against the current URL, as a browser would. */
            jobject next = (*env)->NewObject(env, url_class, (*env)->GetMethodID(env, url_class, "<init>", "(Ljava/net/URL;Ljava/lang/String;)V"), u,
                                             (*env)->NewStringUTF(env, location));
            if (failed(env, "redirect")) {
                (*env)->PopLocalFrame(env, NULL);
                return;
            }
            string_call(env, next, "toString", url, sizeof url);
            (*env)->PopLocalFrame(env, NULL);
            continue;
        }
        if (SDL_strncasecmp(url, "https:", 6) == 0) {
            char missing[256] = "";
            size_t used = 0;
            for (size_t s = 0; s < sizeof security / sizeof security[0]; s++)
                if (!seen[s]) used += (size_t)snprintf(missing + used, sizeof missing - used, "%s%s", used ? ", " : "", security[s]);
            if (used > 0) out_line(OUT_WARN, "Missing security headers: %s", missing);
            else out_line(OUT_GOOD, "All common security headers are set");
        }
        (*env)->PopLocalFrame(env, NULL);
        return;
    }
    if (!job_cancelled()) out_line(OUT_WARN, "Stopped after 6 redirects");
}

#else  /* a computer: no Java */

void run_tls(const char *host, int port)
{
    out_line(OUT_WARN, "TLS inspection uses Android's Java TLS stack; on a computer try: openssl s_client -connect %s:%d", host, port);
}

void run_http(const char *url) { out_line(OUT_WARN, "HTTP uses Android's Java stack; on a computer try: curl -sI %s", url); }

#endif
