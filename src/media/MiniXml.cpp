// MiniXml.cpp  -  media: tiny XML reader

#include "media/MiniXml.h"

#include <cctype>

using namespace std;

const XmlNode* XmlNode::child(const string& n) const {
    for (const auto& c : children)
        if (c->name == n) return c.get();
    return nullptr;
}

vector<const XmlNode*> XmlNode::all(const string& n) const {
    vector<const XmlNode*> out;
    for (const auto& c : children)
        if (c->name == n) out.push_back(c.get());
    return out;
}

string XmlNode::attr(const string& n, const string& fallback) const {
    auto it = attrs.find(n);
    return it == attrs.end() ? fallback : it->second;
}

namespace {

string localName(const string& n) {
    size_t colon = n.find(':');
    return colon == string::npos ? n : n.substr(colon + 1);
}

void appendUtf8(string& out, unsigned long cp) {
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x110000) {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

string decodeEntities(const string& s) {
    string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') { out += s[i]; continue; }
        size_t semi = s.find(';', i);
        if (semi == string::npos || semi - i > 12) { out += s[i]; continue; }
        string e = s.substr(i + 1, semi - i - 1);
        if (e == "amp") out += '&';
        else if (e == "lt") out += '<';
        else if (e == "gt") out += '>';
        else if (e == "quot") out += '"';
        else if (e == "apos") out += '\'';
        else if (e.size() > 1 && e[0] == '#') {
            unsigned long cp = (e[1] == 'x' || e[1] == 'X') ? strtoul(e.c_str() + 2, nullptr, 16)
                                                           : strtoul(e.c_str() + 1, nullptr, 10);
            appendUtf8(out, cp);
        } else {
            out += s.substr(i, semi - i + 1);
        }
        i = semi;
    }
    return out;
}

string trimmed(const string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

struct Parser {
    const string& t;
    size_t p = 0;
    string error;
    int depth = 0;

    bool fail(const string& why) {
        if (error.empty()) error = why;
        return false;
    }

    void skipMisc() {
        for (;;) {
            while (p < t.size() && isspace(static_cast<unsigned char>(t[p]))) ++p;
            if (t.compare(p, 4, "<!--") == 0) {
                size_t e = t.find("-->", p + 4);
                p = e == string::npos ? t.size() : e + 3;
            } else if (t.compare(p, 2, "<?") == 0) {
                size_t e = t.find("?>", p + 2);
                p = e == string::npos ? t.size() : e + 2;
            } else if (t.compare(p, 9, "<!DOCTYPE") == 0) {
                size_t e = t.find('>', p);
                p = e == string::npos ? t.size() : e + 1;
            } else {
                return;
            }
        }
    }

    bool name(string& out) {
        size_t s = p;
        while (p < t.size() && (isalnum(static_cast<unsigned char>(t[p])) || t[p] == ':' || t[p] == '_' ||
                                t[p] == '-' || t[p] == '.'))
            ++p;
        out = t.substr(s, p - s);
        return !out.empty();
    }

    bool element(XmlNode& node) {
        if (++depth > 64) return fail("XML nested too deeply");
        if (p >= t.size() || t[p] != '<') return fail("expected '<'");
        ++p;
        string raw;
        if (!name(raw)) return fail("bad element name");
        node.name = localName(raw);
        // attributes
        for (;;) {
            while (p < t.size() && isspace(static_cast<unsigned char>(t[p]))) ++p;
            if (p >= t.size()) return fail("unexpected end in a tag");
            if (t[p] == '/') {
                if (p + 1 >= t.size() || t[p + 1] != '>') return fail("bad '/'");
                p += 2;
                --depth;
                return true;  // <a/>
            }
            if (t[p] == '>') { ++p; break; }
            string an;
            if (!name(an)) return fail("bad attribute name");
            while (p < t.size() && isspace(static_cast<unsigned char>(t[p]))) ++p;
            if (p >= t.size() || t[p] != '=') return fail("expected '='");
            ++p;
            while (p < t.size() && isspace(static_cast<unsigned char>(t[p]))) ++p;
            if (p >= t.size() || (t[p] != '"' && t[p] != '\'')) return fail("expected a quote");
            char q = t[p++];
            size_t e = t.find(q, p);
            if (e == string::npos) return fail("unclosed attribute");
            node.attrs[localName(an)] = decodeEntities(t.substr(p, e - p));
            p = e + 1;
        }
        // content
        string text;
        for (;;) {
            if (p >= t.size()) return fail("unclosed <" + node.name + ">");
            if (t[p] != '<') {
                size_t e = t.find('<', p);
                if (e == string::npos) e = t.size();
                text += decodeEntities(t.substr(p, e - p));
                p = e;
                continue;
            }
            if (t.compare(p, 4, "<!--") == 0) {
                size_t e = t.find("-->", p + 4);
                if (e == string::npos) return fail("unclosed comment");
                p = e + 3;
            } else if (t.compare(p, 9, "<![CDATA[") == 0) {
                size_t e = t.find("]]>", p + 9);
                if (e == string::npos) return fail("unclosed CDATA");
                text += t.substr(p + 9, e - p - 9);
                p = e + 3;
            } else if (t.compare(p, 2, "</") == 0) {
                p += 2;
                string close;
                if (!name(close) || localName(close) != node.name) return fail("mismatched </" + close + ">");
                while (p < t.size() && isspace(static_cast<unsigned char>(t[p]))) ++p;
                if (p >= t.size() || t[p] != '>') return fail("bad closing tag");
                ++p;
                node.text = trimmed(text);
                --depth;
                return true;
            } else if (t.compare(p, 2, "<?") == 0) {
                size_t e = t.find("?>", p);
                if (e == string::npos) return fail("bad processing instruction");
                p = e + 2;
            } else {
                auto c = make_unique<XmlNode>();
                if (!element(*c)) return false;
                node.children.push_back(move(c));
            }
        }
    }
};

}  // namespace

unique_ptr<XmlNode> parseXml(const string& text, string* error) {
    Parser ps{text, 0, string(), 0};
    // Skip a UTF-8 byte order mark.
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) ps.p = 3;
    ps.skipMisc();
    auto root = make_unique<XmlNode>();
    if (!ps.element(*root)) {
        if (error) *error = ps.error;
        return nullptr;
    }
    return root;
}
