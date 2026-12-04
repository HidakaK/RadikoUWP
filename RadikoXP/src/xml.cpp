#include "xml.h"
#include <cstring>
#include <cstdlib>

const XmlNode* XmlNode::Child(const char* n) const
{
    for (size_t i = 0; i < children.size(); i++)
        if (children[i]->name == n) return children[i].get();
    return nullptr;
}

std::string XmlNode::ChildText(const char* n) const
{
    const XmlNode* c = Child(n);
    return c ? c->text : std::string();
}

std::string XmlNode::Attr(const char* n) const
{
    std::map<std::string, std::string>::const_iterator it = attrs.find(n);
    return it == attrs.end() ? std::string() : it->second;
}

void XmlNode::FindAll(const char* n, std::vector<const XmlNode*>& out) const
{
    for (size_t i = 0; i < children.size(); i++) {
        if (children[i]->name == n) out.push_back(children[i].get());
        children[i]->FindAll(n, out);
    }
}

static void AppendUtf8(std::string& s, unsigned long cp)
{
    if (cp < 0x80) s += (char)cp;
    else if (cp < 0x800) { s += (char)(0xC0 | (cp >> 6)); s += (char)(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { s += (char)(0xE0 | (cp >> 12)); s += (char)(0x80 | ((cp >> 6) & 0x3F)); s += (char)(0x80 | (cp & 0x3F)); }
    else { s += (char)(0xF0 | (cp >> 18)); s += (char)(0x80 | ((cp >> 12) & 0x3F)); s += (char)(0x80 | ((cp >> 6) & 0x3F)); s += (char)(0x80 | (cp & 0x3F)); }
}

// &amp; &lt; &gt; &quot; &apos; &#nn; &#xhh; を展開
static std::string DecodeEntities(const std::string& in)
{
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); i++) {
        if (in[i] != '&') { out += in[i]; continue; }
        size_t semi = in.find(';', i);
        if (semi == std::string::npos || semi - i > 10) { out += in[i]; continue; }
        std::string e = in.substr(i + 1, semi - i - 1);
        if (e == "amp") out += '&';
        else if (e == "lt") out += '<';
        else if (e == "gt") out += '>';
        else if (e == "quot") out += '"';
        else if (e == "apos") out += '\'';
        else if (!e.empty() && e[0] == '#') {
            unsigned long cp = (e.size() > 1 && (e[1] == 'x' || e[1] == 'X'))
                ? strtoul(e.c_str() + 2, NULL, 16) : strtoul(e.c_str() + 1, NULL, 10);
            AppendUtf8(out, cp);
        } else { out += in.substr(i, semi - i + 1); }
        i = semi;
    }
    return out;
}

namespace {
struct Parser {
    const std::string& s;
    size_t p;
    explicit Parser(const std::string& t) : s(t), p(0) {}

    void SkipWs() { while (p < s.size() && (unsigned char)s[p] <= ' ') p++; }

    // コメント・処理命令・DOCTYPE を読み飛ばす
    bool SkipMisc()
    {
        bool any = false;
        for (;;) {
            SkipWs();
            if (s.compare(p, 4, "<!--") == 0) {
                size_t e = s.find("-->", p + 4);
                if (e == std::string::npos) return false;
                p = e + 3; any = true;
            } else if (s.compare(p, 2, "<?") == 0) {
                size_t e = s.find("?>", p + 2);
                if (e == std::string::npos) return false;
                p = e + 2; any = true;
            } else if (s.compare(p, 9, "<!DOCTYPE") == 0) {
                size_t e = s.find('>', p);
                if (e == std::string::npos) return false;
                p = e + 1; any = true;
            } else break;
        }
        (void)any;
        return true;
    }

    std::string Name()
    {
        size_t a = p;
        while (p < s.size()) {
            char c = s[p];
            if ((unsigned char)c <= ' ' || c == '>' || c == '/' || c == '=') break;
            p++;
        }
        return s.substr(a, p - a);
    }

    std::unique_ptr<XmlNode> Element(int depth)
    {
        if (depth > 64 || p >= s.size() || s[p] != '<') return nullptr;
        p++;
        std::unique_ptr<XmlNode> n(new XmlNode);
        n->name = Name();
        if (n->name.empty()) return nullptr;
        // 属性
        for (;;) {
            SkipWs();
            if (p >= s.size()) return nullptr;
            if (s[p] == '/') {
                if (s.compare(p, 2, "/>") != 0) return nullptr;
                p += 2;
                return n;
            }
            if (s[p] == '>') { p++; break; }
            std::string an = Name();
            if (an.empty()) return nullptr;
            SkipWs();
            if (p >= s.size() || s[p] != '=') return nullptr;
            p++;
            SkipWs();
            if (p >= s.size() || (s[p] != '"' && s[p] != '\'')) return nullptr;
            char q = s[p++];
            size_t e = s.find(q, p);
            if (e == std::string::npos) return nullptr;
            n->attrs[an] = DecodeEntities(s.substr(p, e - p));
            p = e + 1;
        }
        // 内容
        std::string raw;
        for (;;) {
            if (p >= s.size()) return nullptr;
            if (s[p] == '<') {
                if (s.compare(p, 9, "<![CDATA[") == 0) {
                    size_t e = s.find("]]>", p + 9);
                    if (e == std::string::npos) return nullptr;
                    n->text += DecodeEntities(raw);
                    raw.clear();
                    n->text += s.substr(p + 9, e - p - 9);
                    p = e + 3;
                } else if (s.compare(p, 4, "<!--") == 0) {
                    size_t e = s.find("-->", p + 4);
                    if (e == std::string::npos) return nullptr;
                    p = e + 3;
                } else if (s.compare(p, 2, "</") == 0) {
                    p += 2;
                    std::string en = Name();
                    SkipWs();
                    if (p >= s.size() || s[p] != '>' || en != n->name) return nullptr;
                    p++;
                    n->text += DecodeEntities(raw);
                    return n;
                } else if (s.compare(p, 2, "<?") == 0) {
                    size_t e = s.find("?>", p + 2);
                    if (e == std::string::npos) return nullptr;
                    p = e + 2;
                } else {
                    std::unique_ptr<XmlNode> c = Element(depth + 1);
                    if (!c) return nullptr;
                    n->children.push_back(std::move(c));
                }
            } else {
                size_t e = s.find('<', p);
                if (e == std::string::npos) return nullptr;
                raw += s.substr(p, e - p);
                p = e;
            }
        }
    }
};
} // namespace

std::unique_ptr<XmlNode> ParseXml(const std::string& text)
{
    Parser ps(text);
    // UTF-8 BOM
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF)
        ps.p = 3;
    if (!ps.SkipMisc()) return nullptr;
    std::unique_ptr<XmlNode> root = ps.Element(0);
    return root;
}
