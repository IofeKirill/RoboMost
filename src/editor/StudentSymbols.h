#pragma once
#include <QMap>
#include <QRegularExpression>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QStringList>

namespace studio::StudentSymbols {
// BASIC variables are shared by subroutines. Collect writes before checking reads.
inline QJsonArray basic(const QString &source, const QStringList &aliases) {
    static const QRegularExpression token(QStringLiteral(R"rx("(?:""|[^"])*"?|'[^\n]*|\bRem\b.*|[\p{L}_][\p{L}\p{N}_]*|\d+(?:\.\d+)?(?:e[+-]?\d+)?|\S)rx"), QRegularExpression::CaseInsensitiveOption);
    static const auto ignore=QStringLiteral("true false to step if then elseif else endif for endfor while endwhile not and or mod goto sub endsub return").split(' ');
    QMap<QString,QString> defined;
    for(const auto &n:aliases) defined[n.toLower()]=n;
    struct Read{QString name;int line,start;};
    QList<Read> reads;
    int line=0;
    for(const auto &s:source.split('\n')) {
        ++line;
        auto it=token.globalMatch(s);
        QList<QRegularExpressionMatch> parts;
        while(it.hasNext())parts.append(it.next());
        auto val=[&](int i){return i<0||i>=parts.size()?QString():parts[i].captured().toLower();};
        for(int i=0;i<parts.size();++i) {
            const auto v=val(i);
            if(v.isEmpty()||(!v[0].isLetter() && v[0]!='_')||ignore.contains(v)||v.startsWith("rem ")||v=="rem") continue;
            const auto prev=val(i-1),next=val(i+1);
            if(prev=="."||prev=="sub"||prev=="goto"||next=="."||next=="("||next==":") continue;
            int k=i+1;
            while(val(k)=="[") {
                int depth=1;++k;
                while(k<parts.size()&&depth){depth+=(val(k)=="[")-(val(k)=="]");++k;}
            }
            if((i==0 || prev=="for" || prev==":") && val(k)=="=")defined[v]=parts[i].captured();
            else reads.append({parts[i].captured(),line,int(parts[i].capturedStart())});
        }
    }
    QJsonArray result;
    for(const auto &r:reads) {
        const auto key=r.name.toLower();
        if(defined.contains(key))continue;
        QString guess;
        for(auto it=defined.begin();it!=defined.end();++it) {
            if(it.key().size()!=key.size()||key.size()<3)continue;
            int diff=0;
            for(int i=0;i<key.size()&&diff<2;i++)diff+=key[i]!=it.key()[i];
            if(diff==1){if(!guess.isEmpty()){guess.clear();break;}guess=it.value();}
        }
        QString msg=QStringLiteral("Переменной «%1» не присвоено значение.").arg(r.name);
        if(!guess.isEmpty())msg+=QStringLiteral(" Возможно, имелось в виду «%1»?").arg(guess);
        result.append(QJsonObject{{"line",r.line},{"start",r.start},{"end",r.start+int(r.name.size())},{"message",msg},{"warning",true}});
        if(result.size()>=100)break;
    }
    return result;
}
inline QStringList python(const QStringList &lines,int at) {
    static const QRegularExpression decl(QStringLiteral(R"(^(\s*)(?:(?:async\s+)?(def|class)\s+([\p{L}_][\p{L}\p{N}_]*)\s*(?:\(([^)]*)\))?|(?:for\s+)?([\p{L}_][\p{L}\p{N}_]*(?:\s*,\s*[\p{L}_][\p{L}\p{N}_]*)*)\s*(?::[^=]+)?(?:=(?!=)|\bin\b)))"));
    static const QRegularExpression arg(QStringLiteral(R"(^\s*\**([\p{L}_][\p{L}\p{N}_]*))"));
    struct Level{int indent;QSet<QString> symbols;};
    QList<Level> stack{{-1,{}}};
    QSet<QString> visible;
    for(int i=0;i<lines.size();i++) {
        const auto &s=lines[i];
        if(s.trimmed().isEmpty()&&i!=at)continue;
        int pad=0;while(pad<s.size()&&s[pad].isSpace())++pad;
        while(stack.size()>1&&pad<=stack.last().indent)stack.removeLast();
        if(i==at)for(const auto &scope:stack)visible.unite(scope.symbols);
        const auto m=decl.match(s);
        if(!m.hasMatch())continue;
        if(!m.captured(3).isEmpty()) {
            stack.last().symbols.insert(m.captured(3));
            stack.append(Level{pad,{}});
            for(const auto &p:m.captured(4).split(',')){
                const auto n=arg.match(p).captured(1);if(!n.isEmpty())stack.last().symbols.insert(n);
            }
        } else for(const auto &p:m.captured(5).split(','))stack.last().symbols.insert(p.trimmed());
    }
    visible.unite(stack.first().symbols);
    auto result=visible.values();result.sort(Qt::CaseInsensitive);return result;
}
}
