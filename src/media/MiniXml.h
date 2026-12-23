// MiniXml.h  -  media: a very small XML reader, enough for DASH manifests.
// Elements, attributes, text, comments, CDATA and the five entities plus &#n;.
// Namespace prefixes are dropped from names ("cenc:pssh" -> "pssh").

#ifndef MINI_XML_H
#define MINI_XML_H

#include <map>
#include <memory>
#include <string>
#include <vector>

struct XmlNode {
    std::string name;
    std::map<std::string, std::string> attrs;
    std::vector<std::unique_ptr<XmlNode>> children;
    std::string text;  // text directly inside this element, trimmed

    const XmlNode* child(const std::string& n) const;
    std::vector<const XmlNode*> all(const std::string& n) const;
    std::string attr(const std::string& n, const std::string& fallback = "") const;
    bool has(const std::string& n) const { return attrs.count(n) != 0; }
};

// Returns the root element, or null (and an error) if the text is not XML.
std::unique_ptr<XmlNode> parseXml(const std::string& text, std::string* error = nullptr);

#endif
