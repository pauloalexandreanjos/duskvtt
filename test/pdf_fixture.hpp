#pragma once
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <vector>

inline std::string pdfFixture(std::string_view title = "DuskVTT Library",
                              unsigned pageCount = 2) {
  std::string kids;
  for (unsigned page = 0; page < pageCount; ++page)
    kids += std::to_string(3 + page) + " 0 R ";
  std::vector<std::string> objects{"<< /Type /Catalog /Pages 2 0 R >>",
                                   "<< /Type /Pages /Kids [" + kids +
                                       "] /Count " + std::to_string(pageCount) +
                                       " >>"};
  for (unsigned page = 0; page < pageCount; ++page)
    objects.push_back("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " +
                      std::string(page % 2 ? "400 300" : "300 400") +
                      "] /Resources << /Font << /F1 " +
                      std::to_string(3 + 2 * pageCount) +
                      " 0 R >> >> /Contents " +
                      std::to_string(3 + pageCount + page) + " 0 R >>");
  for (unsigned page = 0; page < pageCount; ++page) {
    const auto text =
        page == 0 ? std::string(title) : "Page " + std::to_string(page + 1);
    const auto stream = "BT /F1 24 Tf 24 " +
                        std::string(page % 2 ? "240" : "340") + " Td (" + text +
                        ") Tj ET\n";
    objects.push_back("<< /Length " + std::to_string(stream.size()) +
                      " >>\nstream\n" + stream + "endstream");
  }
  objects.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>");
  std::ostringstream out;
  out << "%PDF-1.4\n";
  std::vector<size_t> offsets{0};
  for (size_t i = 0; i < objects.size(); ++i) {
    offsets.push_back(size_t(out.tellp()));
    out << i + 1 << " 0 obj\n" << objects[i] << "\nendobj\n";
  }
  const auto xref = size_t(out.tellp());
  out << "xref\n0 " << offsets.size() << "\n0000000000 65535 f \n";
  for (size_t i = 1; i < offsets.size(); ++i)
    out << std::setfill('0') << std::setw(10) << offsets[i] << " 00000 n \n";
  out << "trailer\n<< /Size " << offsets.size()
      << " /Root 1 0 R >>\nstartxref\n"
      << xref << "\n%%EOF\n";
  return out.str();
}
inline void writePdfFixture(const std::filesystem::path &path,
                            std::string_view title = "DuskVTT Library",
                            unsigned pageCount = 2) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream file(path, std::ios::binary);
  file << pdfFixture(title, pageCount);
}
