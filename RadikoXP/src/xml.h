// radiko の XML (局一覧・番組表・配信 URL) を読むための小さな XML パーサー
#pragma once
#include <string>
#include <vector>
#include <map>
#include <memory>

struct XmlNode {
    std::string name;
    std::map<std::string, std::string> attrs;
    std::string text;                                  // 直下の文字 (エンティティ展開済み)
    std::vector<std::unique_ptr<XmlNode> > children;

    const XmlNode* Child(const char* n) const;
    std::string ChildText(const char* n) const;        // 子要素の文字 (無ければ空)
    std::string Attr(const char* n) const;
    void FindAll(const char* n, std::vector<const XmlNode*>& out) const;  // 子孫を検索
};

// 失敗時は nullptr
std::unique_ptr<XmlNode> ParseXml(const std::string& text);
