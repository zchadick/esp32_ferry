#include "http.h"

#include <curl/curl.h>

#include <cstdio>
#include <filesystem>
#include <fstream>

#include "wsdot_root_ca.h"

namespace sim {

namespace fs = std::filesystem;

namespace {

size_t collect(char* data, size_t size, size_t count, void* body) {
  static_cast<std::string*>(body)->append(data, size * count);
  return size * count;
}

}  // namespace

ferry::HttpGet curlHttp(const std::string& recordDir, const std::string& caFile, ferry::Clock clock) {
  curl_global_init(CURL_GLOBAL_DEFAULT);
  if (!recordDir.empty()) fs::create_directories(recordDir);
  // Trust the WSDOT root (the same one the board uses) rather than the system list, which may lack it.
  // macOS's curl only takes it from a file.
  std::ofstream(caFile, std::ios::binary) << WSDOT_ROOT_CA;

  return [recordDir, caFile, clock](const std::string& url) {
    ferry::HttpResponse response;
    CURL* curl = curl_easy_init();
    if (!curl) return response;
    struct curl_slist* headers = curl_slist_append(nullptr, "Accept: application/json");
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, collect);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response.body);
    curl_easy_setopt(curl, CURLOPT_CAINFO, caFile.c_str());
    CURLcode result = curl_easy_perform(curl);
    if (result != CURLE_OK) {
      fprintf(stderr, "curl: %s (%s)\n", curl_easy_strerror(result), endpointName(url).c_str());
    } else {
      long status = 0;
      curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
      response.reached = true;
      response.status = static_cast<int>(status);
    }
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (!recordDir.empty() && response.reached) {
      std::ofstream(fs::path(recordDir) / recordingName(clock(), url, response.status), std::ios::binary) << response.body;
    }
    return response;
  };
}

}  // namespace sim
