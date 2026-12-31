#include "igui/Gui.hpp"
#include "igui/detail/Grapheme.hpp"

#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <ct/sort.hpp>
#include <ct/stream.hpp>

namespace ig
{

namespace
{

// A row scrolled out above or below: it keeps its state and draws nothing.
bool outOfView(const Rect& row, const Rect& clip)
{
    const float margin = 4.0f;
    return row.y >= clip.y + clip.height + margin || row.y + row.height <= clip.y - margin;
}

float larger(float a, float b)
{
    return a > b ? a : b;
}

static String childStateSection(WidgetId id)
{
    static const char digits[] = "0123456789abcdef";
    String section = "child:";
    for (int shift = 60; shift >= 0; shift -= 4) section.push_back(digits[(id >> shift) & 15u]);
    return section;
}


const float GizmoPi = 3.14159265358979323846f;

// A convenção do ImGui nos rótulos: "Gravar##ficheiro" desenha "Gravar" mas o id
// é a string toda, que é o que permite ter dois widgets com o mesmo texto visível
// e estados separados; "##só-id" não desenha nada. Sem "##" a string sai inteira,
// por isso um rótulo antigo não muda de comportamento.
StringView visibleLabel(StringView label)
{
    for (StringView::size_type i = 0u; i + 1u < label.size(); ++i)
    {
        if (label[i] == '#' && label[i + 1u] == '#') return StringView(label.data(), i);
    }
    return label;
}

// A outra metade da convenção do ImGui: "Gravar como###gravar" desenha "Gravar como"
// (o ## acima) mas o id conta só a partir do "###" - é assim que um título que muda
// ("Ficheiro: x.txt###doc") guarda o mesmo estado, e é isso que o ImHashStr do ImGui
// faz quando encontra o marcador: deita fora o que já tinha e recomeça daí.
StringView idLabel(StringView label)
{
    for (StringView::size_type i = 0u; i + 2u < label.size(); ++i)
    {
        if (label[i] == '#' && label[i + 1u] == '#' && label[i + 2u] == '#')
            return StringView(label.data() + i, label.size() - i);
    }
    return label;
}

// Onde é que um valor cai na pista (0 no mínimo, 1 no máximo): com o flag
// Logarithmic a escala é a do logaritmo do intervalo, como o Logarithmic do ImGui
// - a metade da pista passa a ser a média geométrica dos extremos.
static bool sliderLogarithmic(float minimum, float maximum, unsigned flags)
{
    return (flags & Context::SliderFlags::Logarithmic) != 0u && minimum > 0.0f && maximum > minimum;
}

// As contas do slider e do drag são em double: um valor de 64 bits (ou um que se
// escreve com dez decimais) não cabe num float.
static double sliderNormDouble(double value, double minimum, double maximum, bool logarithmic)
{
    if (logarithmic)
    {
        const double ratio = value > minimum ? value : minimum;
        return log(ratio / minimum) / log(maximum / minimum);
    }
    return (value - minimum) / (maximum - minimum);
}

static double sliderValueFromNormDouble(double norm, double minimum, double maximum,
        bool logarithmic)
{
    if (logarithmic) return minimum * pow(maximum / minimum, norm);
    return minimum + (maximum - minimum) * norm;
}

// Chegar a um fim com o valor ainda do lado de dentro passa para o outro
// (WrapAround). É a regra do ImGui, e é no valor, não na posição: vale para o
// slider (a posição está limitada à pista) e para o arrasto.
static double wrapSliderValueDouble(double next, double value, double minimum, double maximum)
{
    if (next == maximum && value < maximum) return minimum;
    if (next == minimum && value > minimum) return maximum;
    return next;
}

// O parse estrito de um double (o corpo está mais abaixo, junto dos outros
// parsers, e é o mesmo que o campo de texto usava): o formatNumericValue e o
// parseNumericValue precisam dele aqui em cima.
bool parseDoubleText(const String& text, double& result);

// ── O formato do valor (o "%04X", o "%.10f grams" do demo) ───────────────────
// O valor de uma widget numérica sai com um formato fixo (o número do inteiro,
// três decimais), e o demo escreve-o à mão em quase todas: hexadecimal, o
// " grams" agarrado ao número, o "0 < %.10f < 1". Estas funções são o que faz o
// formato do chamador valer para o valor desenhado E para o que ele escreve no
// campo de texto.

// Onde começa a especificação do valor ("%.3f" em "%.3f grams" ou em
// "0 < %.3f < 1"), ou nullptr quando o formato não mostra o valor nenhum. O
// "%%" não conta: é um por-cento, não um valor.
const char* numericSpec(const char* format)
{
    if (!format) return nullptr;
    for (const char* at = format; *at != 0; ++at)
    {
        if (*at != '%') continue;
        if (at[1] == '%')
        {
            ++at;
            continue;
        }
        return at;
    }
    return nullptr;
}

// O tipo da especificação ('d', 'x', 'f', ...), ou 0 quando não há especificação
// ou quando ela não é de um número (um "%s" não é para aqui).
char numericSpecType(const char* spec)
{
    if (!spec || *spec != '%') return 0;
    for (const char* at = spec + 1; *at != 0; ++at)
    {
        const char c = *at;
        if (c == 'd' || c == 'i' || c == 'u' || c == 'o' || c == 'x' || c == 'X' || c == 'f' ||
                c == 'F' || c == 'e' || c == 'E' || c == 'g' || c == 'G' || c == 'a' || c == 'A')
            return c;
        // Uma letra que não seja um comprimento conhecido fecha a especificação:
        // se não está na lista de cima, não é um número.
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
        {
            if (c == 'l' || c == 'h' || c == 'j' || c == 'z' || c == 't') continue;
            return 0;
        }
    }
    return 0;
}

bool numericSpecIsInteger(char type)
{
    return type == 'd' || type == 'i' || type == 'u' || type == 'o' || type == 'x' || type == 'X';
}

bool numericSpecIsUnsigned(char type)
{
    return type == 'u' || type == 'o' || type == 'x' || type == 'X';
}

// O que sai de uma especificação copiada: o comprimento é o que nós pomos, e uma
// largura ou precisão "*" pedia um argumento que o snprintf não recebe.
bool numericSpecDropsChar(char c)
{
    return c == 'l' || c == 'h' || c == 'j' || c == 'z' || c == 't' || c == '*';
}

// O formato do chamador com o comprimento da especificação forçado ao valor que
// lhe vamos passar: um inteiro vai como long long (é o que cobre o s8..u64 todo)
// e um real como double, que é o que a linguagem promove de qualquer forma -
// por isso o "l" do "%lf" sai e o "ll" entra no lugar do comprimento que o
// chamador tiver escrito. O desencontro entre o "%04X" que ele escreveu e o
// valor que passa a ser é o que se evita aqui (é o mesmo que o ImGui faz antes
// do sprintf dele).
//
// Só a primeira especificação é uma conversão: qualquer outro "%" sai como um
// por-cento escrito, porque o snprintf só recebe um valor. Devolve false quando o
// formato não cabe em out, e aí quem chama escreve o valor no formato de sempre.
bool sanitizeNumericFormat(char* out, size_t outSize, const char* format, bool integer)
{
    if (outSize == 0u) return false;
    size_t written = 0u;
    bool converted = false;
    for (const char* at = format; *at != 0; ++at)
    {
        const char c = *at;
        const char type = c == '%' && at[1] != '%' && !converted ? numericSpecType(at) : 0;
        if (c != '%')
        {
            if (written + 1u >= outSize) return false;
            out[written++] = c;
            continue;
        }
        if (type == 0)
        {
            if (written + 2u >= outSize) return false;
            out[written++] = '%';
            out[written++] = '%';
            if (at[1] == '%') ++at;
            continue;
        }
        converted = true;
        // O comprimento só entra numa conversão de inteiro: um "%llg" não existe, e
        // era o que saía daqui quando o valor de um drag de int se escrevia com um
        // "%g".
        const bool length = integer && numericSpecIsInteger(type);
        size_t needed = length ? 4u : 2u;
        const char* spec = at + 1;
        for (const char* p = spec; *p != type; ++p)
            if (!numericSpecDropsChar(*p)) ++needed;
        if (written + needed >= outSize) return false;
        out[written++] = '%';
        for (; *spec != type; ++spec)
            if (!numericSpecDropsChar(*spec)) out[written++] = *spec;
        if (length)
        {
            out[written++] = 'l';
            out[written++] = 'l';
        }
        out[written++] = type;
        at = spec;
    }
    out[written] = 0;
    return true;
}

// O double de trabalho limitado ao tipo antes do cast: fora do intervalo, o cast
// é comportamento indefinido (um u64 no fim da pista guardava 0). Os máximos de
// 64 bits não cabem num double - o 2^63 e o 2^64 que lá ficam já estão fora -,
// por isso esses dois comparam com a potência e escrevem o máximo à mão.
template<typename T>
T scalarClampedTo(double value, double minimum, double maximum)
{
    if (value != value) return T(0);
    return static_cast<T>(value < minimum ? minimum : (value > maximum ? maximum : value));
}

int64_t scalarClampedToS64(double value)
{
    if (value != value) return 0;
    if (value >= 9223372036854775808.0) return INT64_MAX;
    if (value <= -9223372036854775808.0) return INT64_MIN;
    return static_cast<int64_t>(value);
}

uint64_t scalarClampedToU64(double value)
{
    if (value != value || value <= 0.0) return 0u;
    if (value >= 18446744073709551616.0) return UINT64_MAX;
    return static_cast<uint64_t>(value);
}

// O valor escrito com o formato do chamador (as decorações incluídas: o
// "%.10f grams" sai com o " grams"). Sem formato - ou com um que não mostre o
// valor - sai no formato de sempre.
// Um negativo de um inteiro com sinal nos bits do tipo, como o printf o escreve
// num "%X" ou num "%u": o -1 de um int é 0xFFFFFFFF.
unsigned long long twosComplementBits(double value, int bits)
{
    const unsigned long long raw = static_cast<unsigned long long>(scalarClampedToS64(value));
    return bits >= 64 ? raw : raw & ((1ull << bits) - 1ull);
}

// "%.0f" and "%.3f" without the zeros at the end or a "-0", for the values where the plain
// arithmetic cannot round another way than snprintf; 0 for the others.
int formatPlainNumber(char* out, int outSize, double value, bool integer)
{
    const double magnitude = value < 0.0 ? -value : value;
    if (outSize < 24 || !(magnitude < 1.0e9)) return 0;
    const double scaled = integer ? magnitude : magnitude * 1000.0;
    const double whole = floor(scaled);
    const double rest = scaled - whole;
    if (rest > 0.499 && rest < 0.501) return 0;
    unsigned long long digits = static_cast<unsigned long long>(whole) + (rest > 0.5 ? 1u : 0u);
    const bool negative = value < 0.0 && digits != 0u;
    int decimals = integer ? 0 : 3;
    while (decimals > 0 && digits % 10u == 0u)
    {
        digits /= 10u;
        --decimals;
    }
    char reversed[24];
    int count = 0;
    for (; decimals > 0; --decimals, digits /= 10u)
        reversed[count++] = static_cast<char>('0' + digits % 10u);
    if (count > 0) reversed[count++] = '.';
    do
    {
        reversed[count++] = static_cast<char>('0' + digits % 10u);
        digits /= 10u;
    } while (digits != 0u);
    if (negative) reversed[count++] = '-';
    for (int i = 0; i < count; ++i) out[i] = reversed[count - 1 - i];
    out[count] = 0;
    return count;
}

// bits e isSigned dizem o tipo de um inteiro (0 bits: sem tipo conhecido).
int formatNumericValue(char* out, int outSize, double value, bool integer, const char* format,
        int bits = 0, bool isSigned = true)
{
    const char type = numericSpecType(numericSpec(format));
    if (type == 0)
    {
        if (integer)
        {
            const double rounded = value < 0.0 ? -floor(-value + 0.5) : floor(value + 0.5);
            const int plain = formatPlainNumber(out, outSize, rounded, true);
            if (plain > 0) return plain;
            return snprintf(out, static_cast<size_t>(outSize), "%.0f", rounded);
        }
        // Até três casas, sem os zeros do fim: "0.75", "2", "1234.5". É o que
        // deixa escrever à mão por cima do que lá está (um "0.000" não deixava).
        const int plain = formatPlainNumber(out, outSize, value, false);
        if (plain > 0) return plain;
        int length = snprintf(out, static_cast<size_t>(outSize), "%.3f", value);
        if (length > 0 && length < outSize && strchr(out, '.'))
        {
            while (length > 0 && out[length - 1] == '0') out[--length] = 0;
            if (length > 0 && out[length - 1] == '.') out[--length] = 0;
            if (length == 2 && out[0] == '-' && out[1] == '0')
            {
                out[0] = '0';
                out[1] = 0;
                length = 1;
            }
        }
        return length;
    }
    char sanitized[64];
    if (!sanitizeNumericFormat(sanitized, sizeof(sanitized), format, integer))
        return formatNumericValue(out, outSize, value, integer, nullptr, bits, isSigned);
    if (numericSpecIsInteger(type))
    {
        // O valor de um tipo inteiro chega aqui arredondado (ver setScalarValue):
        // passa-se como long long, que é o que o sanitizeNumericFormat pôs na
        // especificação. Um valor maior do que cabe fica no limite do tipo.
        if (numericSpecIsUnsigned(type))
        {
            const unsigned long long shown = value < 0.0 && isSigned && bits > 0
                                                     ? twosComplementBits(value, bits)
                                                     : scalarClampedToU64(value);
            return snprintf(out, static_cast<size_t>(outSize), sanitized, shown);
        }
        return snprintf(out, static_cast<size_t>(outSize), sanitized,
                static_cast<long long>(scalarClampedToS64(value)));
    }
    return snprintf(out, static_cast<size_t>(outSize), sanitized, value);
}

// O que sobra no texto depois do número: nada (um espaço ainda vai), ou a
// legenda do formato - que é o que faz o "1.5 grams" valer 1.5 num campo com o
// formato "%.1f grams" e o "1x" não valer nada num campo sem legenda nenhuma.
bool trailingTextAllowed(const String& text, String::size_type from, const char* format)
{
    String::size_type i = from;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
    if (i == text.size()) return true;
    const char* spec = numericSpec(format);
    if (!spec) return false;
    // A legenda do formato é o que vem depois da especificação do valor.
    const char* suffix = nullptr;
    for (const char* at = spec + 1; *at != 0; ++at)
    {
        const char c = *at;
        if (c == numericSpecType(spec))
        {
            suffix = at + 1;
            break;
        }
    }
    return suffix && *suffix != 0;
}

// O valor escrito à mão no campo de texto de volta a número. O número tem de
// estar no início do texto e ser só um número - um "1x" não vale 1, vale o que lá
// estava, como sempre valeu -, com uma excepção: quando o formato tem legenda
// depois do valor (o "%.10f grams"), o que vier agarrado ao número é do formato e
// não se estranha. A base é a do formato (um "%04X" lê-se em hexadecimal) e o
// número é dos que o C escreve por extenso: nada de "nan", "inf" nem do
// hexadecimal com vírgula flutuante, que o sscanf aceitaria.
// O valor que um float guarda: é com ele que se compara, senão um valor por
// arredondar parecia mudar a cada frame. Um double finito acima do maior float
// fica no maior float (o cast seria indefinido).
double roundedToFloat(double value)
{
    if (value > FLT_MAX && value <= DBL_MAX) return FLT_MAX;
    if (value < -FLT_MAX && value >= -DBL_MAX) return -FLT_MAX;
    return static_cast<double>(static_cast<float>(value));
}

// Quantos caracteres do início do texto são o prefixo literal do formato (o
// "0 < " de "0 < %.3f < 1", com o "%%" a valer um por-cento), ou 0 quando o texto
// não começa por ele inteiro.
String::size_type formatPrefixLength(const String& text, const char* format)
{
    const char* spec = numericSpec(format);
    if (!spec) return 0u;
    String::size_type matched = 0u;
    for (const char* at = format; at < spec; ++at)
    {
        if (matched >= text.size() || text[matched] != *at) return 0u;
        ++matched;
        if (at[0] == '%' && at[1] == '%') ++at;
    }
    return matched;
}

bool parseNumericValue(const String& text, double& out, bool integer, bool singlePrecision,
        const char* format, int bits = 0, bool isSigned = true)
{
    String::size_type i = formatPrefixLength(text, format);
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t')) ++i;
    const String::size_type numberStart = i;
    const bool negative = i < text.size() && text[i] == '-';
    if (i < text.size() && (text[i] == '-' || text[i] == '+')) ++i;

    const char type = numericSpecType(numericSpec(format));
    const bool integerField = integer && numericSpecIsInteger(type);
    int base = 10;
    if (integerField && (type == 'x' || type == 'X')) base = 16;
    else if (integerField && type == 'o')
        base = 8;

    if (!integerField)
    {
        bool digits = false;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9')
        {
            ++i;
            digits = true;
        }
        if (i < text.size() && text[i] == '.')
        {
            ++i;
            while (i < text.size() && text[i] >= '0' && text[i] <= '9')
            {
                ++i;
                digits = true;
            }
        }
        if (!digits) return false;
        if (i < text.size() && (text[i] == 'e' || text[i] == 'E'))
        {
            ++i;
            if (i < text.size() && (text[i] == '-' || text[i] == '+')) ++i;
            bool exponent = false;
            while (i < text.size() && text[i] >= '0' && text[i] <= '9')
            {
                ++i;
                exponent = true;
            }
            if (!exponent) return false;
        }
        const String literal(text.c_str() + numberStart, i - numberStart);
        if (!trailingTextAllowed(text, i, format)) return false;
        double parsed = 0.0;
        // O parse é o de sempre (rejeita o que não é finito e o que não cabe num
        // double), só que agora sobre o número e não sobre o texto todo.
        if (!parseDoubleText(literal, parsed)) return false;
        // Num campo de um float, um número que só cabe num double não entra: sem
        // isto um "1e99" escrito à mão virava infinito ao passar a float.
        if (singlePrecision && (parsed > FLT_MAX || parsed < -FLT_MAX)) return false;
        out = parsed;
        return true;
    }

    // Inteiro: os dígitos da base (com o "0x" à frente a valer para o
    // hexadecimal, como no printf) e mais nada.
    if (base == 16 && i + 1u < text.size() && text[i] == '0' &&
            (text[i + 1u] == 'x' || text[i + 1u] == 'X'))
        i += 2u;
    bool digits = false;
    bool overflowed = false;
    unsigned long long magnitude = 0ull;
    for (; i < text.size(); ++i)
    {
        const char c = text[i];
        int digit = -1;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (base == 16 && c >= 'a' && c <= 'f')
            digit = c - 'a' + 10;
        else if (base == 16 && c >= 'A' && c <= 'F')
            digit = c - 'A' + 10;
        if (digit < 0 || digit >= base) break;
        digits = true;
        // Cresce até saturar (não há um valor maior que este para onde ir), em
        // qualquer base: o limite é o que ainda cabe depois de multiplicar e somar.
        const unsigned long long ubase = static_cast<unsigned long long>(base);
        const unsigned long long udigit = static_cast<unsigned long long>(digit);
        if (magnitude > (ULLONG_MAX - udigit) / ubase)
        {
            magnitude = ULLONG_MAX;
            overflowed = true;
        }
        else
            magnitude = magnitude * ubase + udigit;
    }
    if (!digits) return false;
    if (!trailingTextAllowed(text, i, format)) return false;
    // Um formato sem sinal num tipo com sinal lê o complemento para dois dos bits do
    // tipo: o "FFFFFFFF" de um int é -1 (é o caminho inverso do formatNumericValue).
    // Um número maior do que os bits do tipo não é um negativo: fica no máximo.
    if (!negative && !overflowed && isSigned && bits > 0 && numericSpecIsUnsigned(type))
    {
        const unsigned long long half = bits >= 64 ? (1ull << 63) : (1ull << (bits - 1));
        const unsigned long long top = bits >= 64 ? ULLONG_MAX : (1ull << bits) - 1ull;
        if (magnitude >= half && magnitude <= top)
        {
            out = bits >= 64 ? -static_cast<double>(~magnitude + 1ull)
                             : static_cast<double>(magnitude) - static_cast<double>(top) - 1.0;
            return true;
        }
    }
    const double signedValue = static_cast<double>(magnitude);
    out = negative ? -signedValue : signedValue;
    return true;
}

// The code point at text and how many bytes it takes; a bad sequence is U+FFFD, one byte.
// The font module has a decoder, but it is optional.
StringView::size_type readCodePoint(const char* text, StringView::size_type size,
        uint32_t& codepoint)
{
    const unsigned char first = static_cast<unsigned char>(text[0]);
    codepoint = first;
    if (first < 0x80u) return 1u;
    const StringView::size_type length =
            first >= 0xC2u && first < 0xE0u ? 2u
            : (first & 0xF0u) == 0xE0u      ? 3u
            : first >= 0xF0u && first < 0xF5u ? 4u
                                              : 0u;
    uint32_t value = first & (0x7Fu >> length);
    bool valid = length != 0u && length <= size;
    for (StringView::size_type i = 1u; valid && i < length; ++i)
    {
        const unsigned char next = static_cast<unsigned char>(text[i]);
        valid = (next & 0xC0u) == 0x80u;
        value = (value << 6) | (next & 0x3Fu);
    }
    if (valid && length == 3u) valid = value >= 0x800u && (value < 0xD800u || value > 0xDFFFu);
    if (valid && length == 4u) valid = value >= 0x10000u && value <= 0x10FFFFu;
    codepoint = valid ? value : 0xFFFDu;
    return valid ? length : 1u;
}

// The value as the format writes it, so what is kept is what is shown.
double roundToFormat(double value, const char* format)
{
    char buffer[64];
    const int length = formatNumericValue(buffer, static_cast<int>(sizeof(buffer)), value, false,
            format);
    if (length <= 0 || length >= static_cast<int>(sizeof(buffer))) return value;
    double parsed = value;
    return parseNumericValue(String(buffer), parsed, false, false, format) ? parsed : value;
}


// A one pixel border drawn as two nested rounded fills: cheaper than stroking
// the outline segment by segment, and both silhouettes are anti-aliased.
void drawFrame(DrawList& list, const Rect& rect, const Color& fill, const Color& border,
        float radius, const Rect& clip)
{
    if (border.a == 0u || rect.width <= 2.0f || rect.height <= 2.0f)
    {
        list.addRectFilledRounded(rect, radius, fill, clip);
        return;
    }
    list.addRectFilledRounded(rect, radius, border, clip);
    list.addRectFilledRounded(
            Rect(rect.x + 1.0f, rect.y + 1.0f, rect.width - 2.0f, rect.height - 2.0f),
            radius > 1.0f ? radius - 1.0f : 0.0f, fill, clip);
}

enum GizmoAxis2D : uint8_t
{
    GizmoAxisNone,
    GizmoAxisX,
    GizmoAxisY,
    GizmoAxisXY
};

enum GizmoAxis3D : uint8_t
{
    Gizmo3DAxisNone,
    Gizmo3DAxisX,
    Gizmo3DAxisY,
    Gizmo3DAxisZ,
    Gizmo3DAxisXYZ,
    Gizmo3DAxisXY,
    Gizmo3DAxisXZ,
    Gizmo3DAxisYZ
};

struct Gizmo3DProjector
{
    Rect viewport;
    const float* view;
    const float* projection;
};

float snapGizmoValue(float value, float increment)
{
    return increment > 0.0f ? roundf(value / increment) * increment : value;
}

float unwrapGizmoAngle(float raw, float& previousRaw, float& swept)
{
    float step = raw - previousRaw;
    while (step > GizmoPi) step -= GizmoPi * 2.0f;
    while (step < -GizmoPi) step += GizmoPi * 2.0f;
    previousRaw = raw;
    swept += step;
    return swept;
}

float snapGizmoScale(float value, float increment)
{
    const float minimum = 0.01f;
    const float snapped = snapGizmoValue(value > minimum ? value : minimum, increment);
    if (snapped >= minimum) return snapped;
    return increment > 0.0f ? ceilf(minimum / increment) * increment : minimum;
}

float absoluteValue(float value)
{
    return value < 0.0f ? -value : value;
}

GizmoAxis2D hitGizmo2D(Gizmo2DMode mode, const Vec2& pointer, const Vec2& center, const Vec2& axisX,
        const Vec2& axisY, float axisLength)
{
    const float deltaX = pointer.x - center.x;
    const float deltaY = pointer.y - center.y;
    if (mode == Gizmo2DMode::Rotate)
    {
        const float distance = sqrtf(deltaX * deltaX + deltaY * deltaY);
        return absoluteValue(distance - axisLength * 0.82f) <= 8.0f ? GizmoAxisXY : GizmoAxisNone;
    }

    const float localX = deltaX * axisX.x + deltaY * axisX.y;
    const float localY = deltaX * axisY.x + deltaY * axisY.y;
    if (absoluteValue(localX) <= 9.0f && absoluteValue(localY) <= 9.0f) return GizmoAxisXY;
    if (localX >= 8.0f && localX <= axisLength + 10.0f && absoluteValue(localY) <= 8.0f)
        return GizmoAxisX;
    if (localY >= 8.0f && localY <= axisLength + 10.0f && absoluteValue(localX) <= 8.0f)
        return GizmoAxisY;
    return GizmoAxisNone;
}

Vec3 addGizmo3D(const Vec3& a, const Vec3& b)
{
    return Vec3(a.x + b.x, a.y + b.y, a.z + b.z);
}

Vec3 scaleGizmo3D(const Vec3& value, float scale)
{
    return Vec3(value.x * scale, value.y * scale, value.z * scale);
}

Vec3 gizmo3DAxisVector(GizmoAxis3D axis)
{
    if (axis == Gizmo3DAxisX) return Vec3(1.0f, 0.0f, 0.0f);
    if (axis == Gizmo3DAxisY) return Vec3(0.0f, 1.0f, 0.0f);
    return Vec3(0.0f, 0.0f, 1.0f);
}

bool projectGizmo3D(const Gizmo3DProjector& projector, const Vec3& world, Vec2& screen)
{
    const float viewX = projector.view[0] * world.x + projector.view[4] * world.y +
                        projector.view[8] * world.z + projector.view[12];
    const float viewY = projector.view[1] * world.x + projector.view[5] * world.y +
                        projector.view[9] * world.z + projector.view[13];
    const float viewZ = projector.view[2] * world.x + projector.view[6] * world.y +
                        projector.view[10] * world.z + projector.view[14];
    const float viewW = projector.view[3] * world.x + projector.view[7] * world.y +
                        projector.view[11] * world.z + projector.view[15];
    const float clipX = projector.projection[0] * viewX + projector.projection[4] * viewY +
                        projector.projection[8] * viewZ + projector.projection[12] * viewW;
    const float clipY = projector.projection[1] * viewX + projector.projection[5] * viewY +
                        projector.projection[9] * viewZ + projector.projection[13] * viewW;
    const float clipW = projector.projection[3] * viewX + projector.projection[7] * viewY +
                        projector.projection[11] * viewZ + projector.projection[15] * viewW;
    // Behind the camera (or on its plane) w is not positive, and dividing by it
    // would mirror the point onto the screen.
    if (clipW < 0.00001f) return false;
    const float inverseW = 1.0f / clipW;
    screen.x = projector.viewport.x + (clipX * inverseW * 0.5f + 0.5f) * projector.viewport.width;
    screen.y = projector.viewport.y + (0.5f - clipY * inverseW * 0.5f) * projector.viewport.height;
    return true;
}

float gizmo3DSegmentDistance(const Vec2& point, const Vec2& from, const Vec2& to)
{
    const float dx = to.x - from.x;
    const float dy = to.y - from.y;
    const float lengthSquared = dx * dx + dy * dy;
    if (lengthSquared <= 0.0001f) return 100000.0f;
    float t = ((point.x - from.x) * dx + (point.y - from.y) * dy) / lengthSquared;
    t = clamp(t, 0.0f, 1.0f);
    const float offsetX = from.x + dx * t - point.x;
    const float offsetY = from.y + dy * t - point.y;
    return sqrtf(offsetX * offsetX + offsetY * offsetY);
}

float gizmo3DCross(const Vec2& a, const Vec2& b, const Vec2& point)
{
    return (a.x - point.x) * (b.y - point.y) - (a.y - point.y) * (b.x - point.x);
}

bool gizmo3DPointInQuad(const Vec2& point, const Vec2& a, const Vec2& b, const Vec2& c,
        const Vec2& d)
{
    const float first = gizmo3DCross(a, b, point);
    const float second = gizmo3DCross(b, c, point);
    const float third = gizmo3DCross(c, d, point);
    const float fourth = gizmo3DCross(d, a, point);
    const bool hasNegative = first < 0.0f || second < 0.0f || third < 0.0f || fourth < 0.0f;
    const bool hasPositive = first > 0.0f || second > 0.0f || third > 0.0f || fourth > 0.0f;
    return !(hasNegative && hasPositive);
}

void gizmo3DRingBasis(GizmoAxis3D axis, Vec3& u, Vec3& v)
{
    if (axis == Gizmo3DAxisX)
    {
        u = Vec3(0.0f, 1.0f, 0.0f);
        v = Vec3(0.0f, 0.0f, 1.0f);
    }
    else if (axis == Gizmo3DAxisY)
    {
        u = Vec3(1.0f, 0.0f, 0.0f);
        v = Vec3(0.0f, 0.0f, 1.0f);
    }
    else
    {
        u = Vec3(1.0f, 0.0f, 0.0f);
        v = Vec3(0.0f, 1.0f, 0.0f);
    }
}

// ── Ray helpers ──────────────────────────────────────────────────────────────
// A rotation has to be measured on the ring the user grabbed, not on the screen:
// the screen angle of an ellipse has nothing to do with the turn of the model.
// That needs the pointer's ray, and therefore the inverse of the matrices the
// caller handed in, so the immediate core inverts a 4x4 of its own (nothing
// here may use the STL).

void gizmo3DMultiply(const float* left, const float* right, float* out)
{
    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row)
        {
            float sum = 0.0f;
            for (int step = 0; step < 4; ++step)
                sum += left[step * 4 + row] * right[column * 4 + step];
            out[column * 4 + row] = sum;
        }
}

bool gizmo3DInvert(const float* matrix, float* out)
{
    const float c0 = matrix[0], c1 = matrix[1], c2 = matrix[2], c3 = matrix[3];
    const float c4 = matrix[4], c5 = matrix[5], c6 = matrix[6], c7 = matrix[7];
    const float c8 = matrix[8], c9 = matrix[9], c10 = matrix[10], c11 = matrix[11];
    const float c12 = matrix[12], c13 = matrix[13], c14 = matrix[14], c15 = matrix[15];

    const float s0 = c0 * c5 - c1 * c4;
    const float s1 = c0 * c6 - c2 * c4;
    const float s2 = c0 * c7 - c3 * c4;
    const float s3 = c1 * c6 - c2 * c5;
    const float s4 = c1 * c7 - c3 * c5;
    const float s5 = c2 * c7 - c3 * c6;
    const float s6 = c8 * c13 - c9 * c12;
    const float s7 = c8 * c14 - c10 * c12;
    const float s8 = c8 * c15 - c11 * c12;
    const float s9 = c9 * c14 - c10 * c13;
    const float s10 = c9 * c15 - c11 * c13;
    const float s11 = c10 * c15 - c11 * c14;

    const float determinant = s0 * s11 - s1 * s10 + s2 * s9 + s3 * s8 - s4 * s7 + s5 * s6;
    if (absoluteValue(determinant) < 1e-20f) return false;
    const float inverse = 1.0f / determinant;

    out[0] = (c5 * s11 - c6 * s10 + c7 * s9) * inverse;
    out[1] = (c2 * s10 - c1 * s11 - c3 * s9) * inverse;
    out[2] = (c13 * s5 - c14 * s4 + c15 * s3) * inverse;
    out[3] = (c10 * s4 - c9 * s5 - c11 * s3) * inverse;
    out[4] = (c6 * s8 - c4 * s11 - c7 * s7) * inverse;
    out[5] = (c0 * s11 - c2 * s8 + c3 * s7) * inverse;
    out[6] = (c14 * s2 - c12 * s5 - c15 * s1) * inverse;
    out[7] = (c8 * s5 - c10 * s2 + c11 * s1) * inverse;
    out[8] = (c4 * s10 - c5 * s8 + c7 * s6) * inverse;
    out[9] = (c1 * s8 - c0 * s10 - c3 * s6) * inverse;
    out[10] = (c12 * s4 - c13 * s2 + c15 * s0) * inverse;
    out[11] = (c9 * s2 - c8 * s4 - c11 * s0) * inverse;
    out[12] = (c5 * s7 - c4 * s9 - c6 * s6) * inverse;
    out[13] = (c0 * s9 - c1 * s7 + c2 * s6) * inverse;
    out[14] = (c13 * s1 - c12 * s3 - c14 * s0) * inverse;
    out[15] = (c8 * s3 - c9 * s1 + c10 * s0) * inverse;
    return true;
}

// The world ray under a pixel of the gizmo's viewport.
bool gizmo3DRayThrough(const Gizmo3DProjector& projector, const Vec2& pixel, Vec3& origin,
        Vec3& direction)
{
    float combined[16];
    float inverse[16];
    gizmo3DMultiply(projector.projection, projector.view, combined);
    if (!gizmo3DInvert(combined, inverse)) return false;

    const float horizontal =
            (pixel.x - projector.viewport.x) / projector.viewport.width * 2.0f - 1.0f;
    const float vertical =
            1.0f - (pixel.y - projector.viewport.y) / projector.viewport.height * 2.0f;
    const float nearPoint[4] = { horizontal, vertical, -0.5f, 1.0f };
    const float farPoint[4] = { horizontal, vertical, 0.5f, 1.0f };
    float nearWorld[4];
    float farWorld[4];
    for (int row = 0; row < 4; ++row)
    {
        nearWorld[row] = inverse[row] * nearPoint[0] + inverse[4 + row] * nearPoint[1] +
                         inverse[8 + row] * nearPoint[2] + inverse[12 + row] * nearPoint[3];
        farWorld[row] = inverse[row] * farPoint[0] + inverse[4 + row] * farPoint[1] +
                        inverse[8 + row] * farPoint[2] + inverse[12 + row] * farPoint[3];
    }
    if (absoluteValue(nearWorld[3]) < 1e-8f || absoluteValue(farWorld[3]) < 1e-8f) return false;
    const float nearScale = 1.0f / nearWorld[3];
    const float farScale = 1.0f / farWorld[3];
    origin = Vec3(nearWorld[0] * nearScale, nearWorld[1] * nearScale, nearWorld[2] * nearScale);
    const Vec3 far(farWorld[0] * farScale, farWorld[1] * farScale, farWorld[2] * farScale);
    const float dx = far.x - origin.x;
    const float dy = far.y - origin.y;
    const float dz = far.z - origin.z;
    const float length = sqrtf(dx * dx + dy * dy + dz * dz);
    if (length < 1e-8f) return false;
    direction = Vec3(dx / length, dy / length, dz / length);
    return true;
}

// The radius of the ring that goes round every handle, which turns the target
// the way the screen is turned. Zero when the handles do not project at all.
float gizmo3DOuterRadius(const Gizmo3DProjector& projector, const Transform3D& transform,
        float axisLength)
{
    Vec2 center;
    if (!projectGizmo3D(projector, transform.position, center)) return 0.0f;
    float outer = 0.0f;
    for (uint8_t index = Gizmo3DAxisX; index <= Gizmo3DAxisZ; ++index)
    {
        Vec2 endpoint;
        if (!projectGizmo3D(projector,
                    addGizmo3D(transform.position,
                            scaleGizmo3D(gizmo3DAxisVector(static_cast<GizmoAxis3D>(index)),
                                    axisLength)),
                    endpoint))
            continue;
        const float dx = endpoint.x - center.x;
        const float dy = endpoint.y - center.y;
        const float radius = sqrtf(dx * dx + dy * dy);
        if (radius > outer) outer = radius;
    }
    return outer * 1.15f;
}

// The direction the camera looks, into the scene: the third row of a view
// matrix is the camera's own z axis, which points from the target back to the
// eye.
Vec3 gizmo3DViewDirection(const Gizmo3DProjector& projector)
{
    return Vec3(-projector.view[2], -projector.view[6], -projector.view[10]);
}

// A corner of the box the handles move, in world space: the transform's own
// matrix, with its rotation read as Euler degrees in X, then Y, then Z order -
// the order the handles write it in.
Vec3 gizmo3DModelPoint(const Transform3D& transform, float cornerX, float cornerY, float cornerZ,
        float halfSize)
{
    const float rotationX = transform.rotation.x * GizmoPi / 180.0f;
    const float rotationY = transform.rotation.y * GizmoPi / 180.0f;
    const float rotationZ = transform.rotation.z * GizmoPi / 180.0f;
    float x = cornerX * halfSize * transform.scale.x;
    float y = cornerY * halfSize * transform.scale.y;
    float z = cornerZ * halfSize * transform.scale.z;
    float turned = y * cosf(rotationX) - z * sinf(rotationX);
    z = y * sinf(rotationX) + z * cosf(rotationX);
    y = turned;
    turned = x * cosf(rotationY) + z * sinf(rotationY);
    z = -x * sinf(rotationY) + z * cosf(rotationY);
    x = turned;
    turned = x * cosf(rotationZ) - y * sinf(rotationZ);
    y = x * sinf(rotationZ) + y * cosf(rotationZ);
    x = turned;
    return Vec3(transform.position.x + x, transform.position.y + y, transform.position.z + z);
}

// The same turn without the scale, for a face normal.
Vec3 gizmo3DModelNormal(const Transform3D& transform, float normalX, float normalY, float normalZ)
{
    Transform3D rotationOnly;
    rotationOnly.rotation = transform.rotation;
    return gizmo3DModelPoint(rotationOnly, normalX, normalY, normalZ, 1.0f);
}

// The box the handles move: the object a modelling tool would show, so a turn,
// a shift or a stretch is visible while it happens. Six quads sorted back to
// front and filled opaque need no depth buffer; the outline is drawn only round
// the faces that face the camera, the way a wireframe overlay hides the edges
// behind the solid.
void drawGizmo3DModel(const Gizmo3DProjector& projector, const Transform3D& transform,
        float halfSize, const Rect& clip, DrawList* drawList)
{
    Vec2 corners[8];
    float depth[8];
    for (int corner = 0; corner < 8; ++corner)
    {
        const Vec3 world = gizmo3DModelPoint(transform, (corner & 1) ? 1.0f : -1.0f,
                (corner & 2) ? 1.0f : -1.0f, (corner & 4) ? 1.0f : -1.0f, halfSize);
        if (!projectGizmo3D(projector, world, corners[corner])) return;
        depth[corner] = projector.view[2] * world.x + projector.view[6] * world.y +
                        projector.view[10] * world.z + projector.view[14];
    }

    const int faces[6][4] = { { 0, 2, 6, 4 }, { 1, 5, 7, 3 }, { 0, 4, 5, 1 }, { 2, 3, 7, 6 },
        { 0, 1, 3, 2 }, { 4, 6, 7, 5 } };
    const float normals[6][3] = { { -1.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f },
        { 0.0f, -1.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, -1.0f }, { 0.0f, 0.0f, 1.0f } };
    // A lamp just above the eye, so the top of the box reads brighter than its
    // sides and the faces do not all come out the same grey.
    const Vec3 view = gizmo3DViewDirection(projector);
    float lightX = -view.x;
    float lightY = -view.y + 0.75f;
    float lightZ = -view.z;
    const float lightLength = sqrtf(lightX * lightX + lightY * lightY + lightZ * lightZ);
    lightX /= lightLength;
    lightY /= lightLength;
    lightZ /= lightLength;

    const Color base(206u, 209u, 216u, 255u);
    const Color outline(238u, 150u, 62u, 255u);
    int order[6] = { 0, 1, 2, 3, 4, 5 };
    float faceDepth[6];
    float faceLight[6];
    bool visible[6];
    for (int face = 0; face < 6; ++face)
    {
        const Vec3 normal =
                gizmo3DModelNormal(transform, normals[face][0], normals[face][1], normals[face][2]);
        faceDepth[face] = (depth[faces[face][0]] + depth[faces[face][1]] + depth[faces[face][2]] +
                                  depth[faces[face][3]]) *
                          0.25f;
        visible[face] = normal.x * view.x + normal.y * view.y + normal.z * view.z < 0.0f;
        const float lambert = normal.x * lightX + normal.y * lightY + normal.z * lightZ;
        faceLight[face] = 0.42f + 0.58f * (lambert > 0.0f ? lambert : 0.0f);
    }
    for (int index = 1; index < 6; ++index)
    {
        const int value = order[index];
        int position = index - 1;
        while (position >= 0 && faceDepth[order[position]] > faceDepth[value])
        {
            order[position + 1] = order[position];
            --position;
        }
        order[position + 1] = value;
    }
    for (int index = 0; index < 6; ++index)
    {
        const int face = order[index];
        Vec2 quad[4];
        for (int corner = 0; corner < 4; ++corner) quad[corner] = corners[faces[face][corner]];
        float shade = faceLight[face];
        if (shade > 1.0f) shade = 1.0f;
        drawList->addPolygonFilled(Span<const Vec2>(quad),
                Color(static_cast<uint8_t>(static_cast<float>(base.r) * shade),
                        static_cast<uint8_t>(static_cast<float>(base.g) * shade),
                        static_cast<uint8_t>(static_cast<float>(base.b) * shade), base.a),
                clip);
    }
    for (int face = 0; face < 6; ++face)
    {
        if (!visible[face]) continue;
        for (int corner = 0; corner < 4; ++corner)
            drawList->addLine(corners[faces[face][corner]], corners[faces[face][(corner + 1) % 4]],
                    outline, clip, 1.5f);
    }
}

// Where the pointer's ray crosses the plane of a ring, measured from the target.
bool gizmo3DRingPoint(const Gizmo3DProjector& projector, const Vec2& pixel, const Vec3& centre,
        const Vec3& normal, Vec3& local)
{
    Vec3 origin;
    Vec3 direction;
    if (!gizmo3DRayThrough(projector, pixel, origin, direction)) return false;
    const float denominator =
            direction.x * normal.x + direction.y * normal.y + direction.z * normal.z;
    if (absoluteValue(denominator) < 1e-6f) return false;
    const float toCentreX = centre.x - origin.x;
    const float toCentreY = centre.y - origin.y;
    const float toCentreZ = centre.z - origin.z;
    const float distance =
            (toCentreX * normal.x + toCentreY * normal.y + toCentreZ * normal.z) / denominator;
    local = Vec3(origin.x + direction.x * distance - centre.x,
            origin.y + direction.y * distance - centre.y,
            origin.z + direction.z * distance - centre.z);
    return true;
}

// The turn from one vector to the other around `normal`, signed. This is the
// measurement ImGuizmo makes in ComputeAngleOnPlan: an acos of the two unit
// vectors, with the sign taken from the side the cross product falls on.
float gizmo3DSweptAngle(const Vec3& normal, const Vec3& from, const Vec3& to)
{
    const float fromLength = sqrtf(from.x * from.x + from.y * from.y + from.z * from.z);
    const float toLength = sqrtf(to.x * to.x + to.y * to.y + to.z * to.z);
    if (fromLength < 1e-6f || toLength < 1e-6f) return 0.0f;
    const Vec3 a(from.x / fromLength, from.y / fromLength, from.z / fromLength);
    const Vec3 b(to.x / toLength, to.y / toLength, to.z / toLength);
    const float dot = a.x * b.x + a.y * b.y + a.z * b.z;
    const float crossX = a.y * b.z - a.z * b.y;
    const float crossY = a.z * b.x - a.x * b.z;
    const float crossZ = a.x * b.y - a.y * b.x;
    const float side = crossX * normal.x + crossY * normal.y + crossZ * normal.z;
    // atan2 of the cross product and the dot, not acos of the dot: two identical
    // vectors have a dot of 1, where acos only gives zero to within its own
    // rounding, and that rounding was enough to nudge the model on a press that
    // did not move.
    const float angle = atan2f(sqrtf(crossX * crossX + crossY * crossY + crossZ * crossZ), dot);
    return side < 0.0f ? -angle : angle;
}

GizmoAxis3D hitGizmo3D(Gizmo3DMode mode, const Vec2& pointer, const Transform3D& transform,
        const Gizmo3DProjector& projector, float axisLength)
{
    Vec2 center;
    if (!projectGizmo3D(projector, transform.position, center)) return Gizmo3DAxisNone;
    const float centerX = pointer.x - center.x;
    const float centerY = pointer.y - center.y;
    if (centerX * centerX + centerY * centerY <= 64.0f) return Gizmo3DAxisXYZ;

    // A ring is grabbed where the pointer's ray crosses its plane, not where the
    // nearest point of the drawn curve happens to be: the drawing is an ellipse,
    // so measuring against it would make a ring seen edge-on grabbable along its
    // whole length.
    if (mode == Gizmo3DMode::Rotate)
    {
        float bestRingDistance = 9.0f;
        GizmoAxis3D bestRing = Gizmo3DAxisNone;
        for (uint8_t index = Gizmo3DAxisX; index <= Gizmo3DAxisZ; ++index)
        {
            const GizmoAxis3D axis = static_cast<GizmoAxis3D>(index);
            const Vec3 normal = gizmo3DAxisVector(axis);
            Vec3 local;
            if (!gizmo3DRingPoint(projector, pointer, transform.position, normal, local)) continue;
            const Vec3 view = gizmo3DViewDirection(projector);
            if (local.x * view.x + local.y * view.y + local.z * view.z > 0.0f)
                continue; // the far half, where nothing is drawn
            const float localLength =
                    sqrtf(local.x * local.x + local.y * local.y + local.z * local.z);
            if (localLength < 1e-6f) continue;
            Vec2 onRing;
            if (!projectGizmo3D(projector,
                        addGizmo3D(transform.position,
                                scaleGizmo3D(local, axisLength / localLength)),
                        onRing))
                continue;
            const float offsetX = onRing.x - pointer.x;
            const float offsetY = onRing.y - pointer.y;
            const float distance = sqrtf(offsetX * offsetX + offsetY * offsetY);
            if (distance < bestRingDistance)
            {
                bestRingDistance = distance;
                bestRing = axis;
            }
        }

        // The ring around every handle turns the target the way the screen is
        // turned: the handle a model that is not axis aligned needs, and the one
        // the eye reaches for first.
        const float outerRadius = gizmo3DOuterRadius(projector, transform, axisLength);
        if (outerRadius > 0.0f)
        {
            const float offsetX = pointer.x - center.x;
            const float offsetY = pointer.y - center.y;
            const float distance =
                    absoluteValue(sqrtf(offsetX * offsetX + offsetY * offsetY) - outerRadius);
            if (distance < bestRingDistance) bestRing = Gizmo3DAxisXYZ;
        }
        return bestRing;
    }

    float bestDistance = 9.0f;
    GizmoAxis3D bestAxis = Gizmo3DAxisNone;
    for (uint8_t index = Gizmo3DAxisX; index <= Gizmo3DAxisZ; ++index)
    {
        const GizmoAxis3D axis = static_cast<GizmoAxis3D>(index);
        Vec2 endpoint;
        if (!projectGizmo3D(projector,
                    addGizmo3D(transform.position,
                            scaleGizmo3D(gizmo3DAxisVector(axis), axisLength)),
                    endpoint))
            continue;
        const float distance = gizmo3DSegmentDistance(pointer, center, endpoint);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            bestAxis = axis;
        }
    }
    if (bestAxis != Gizmo3DAxisNone) return bestAxis;

    const GizmoAxis3D planeAxes[] = { Gizmo3DAxisXY, Gizmo3DAxisXZ, Gizmo3DAxisYZ };
    const int planeFirst[] = { 0, 0, 1 };
    const int planeSecond[] = { 1, 2, 2 };
    for (int plane = 0; plane < 3; ++plane)
    {
        const Vec3 firstAxis =
                gizmo3DAxisVector(static_cast<GizmoAxis3D>(planeFirst[plane] + Gizmo3DAxisX));
        const Vec3 secondAxis =
                gizmo3DAxisVector(static_cast<GizmoAxis3D>(planeSecond[plane] + Gizmo3DAxisX));
        Vec2 corners[4];
        bool valid = true;
        const float offsets[][2] = { { 0.28f, 0.28f }, { 0.62f, 0.28f }, { 0.62f, 0.62f },
            { 0.28f, 0.62f } };
        for (int corner = 0; corner < 4; ++corner)
        {
            const Vec3 world = addGizmo3D(transform.position,
                    addGizmo3D(scaleGizmo3D(firstAxis, offsets[corner][0] * axisLength),
                            scaleGizmo3D(secondAxis, offsets[corner][1] * axisLength)));
            if (!projectGizmo3D(projector, world, corners[corner])) valid = false;
        }
        if (valid && gizmo3DPointInQuad(pointer, corners[0], corners[1], corners[2], corners[3]))
            return planeAxes[plane];
    }
    return Gizmo3DAxisNone;
}

Color colorFromHsv(float hue, float saturation, float value, uint8_t alpha)
{
    hue = hue < 0.0f ? hue + 1.0f : (hue >= 1.0f ? hue - 1.0f : hue);
    saturation = clamp(saturation, 0.0f, 1.0f);
    value = clamp(value, 0.0f, 1.0f);
    const float scaled = hue * 6.0f;
    const int sector = static_cast<int>(scaled);
    const float fraction = scaled - static_cast<float>(sector);
    const float p = value * (1.0f - saturation);
    const float q = value * (1.0f - saturation * fraction);
    const float t = value * (1.0f - saturation * (1.0f - fraction));
    float red = value;
    float green = t;
    float blue = p;
    switch (sector % 6)
    {
        case 0:
            red = value;
            green = t;
            blue = p;
            break;
        case 1:
            red = q;
            green = value;
            blue = p;
            break;
        case 2:
            red = p;
            green = value;
            blue = t;
            break;
        case 3:
            red = p;
            green = q;
            blue = value;
            break;
        case 4:
            red = t;
            green = p;
            blue = value;
            break;
        default:
            red = value;
            green = p;
            blue = q;
            break;
    }
    return Color(static_cast<uint8_t>(red * 255.0f + 0.5f),
            static_cast<uint8_t>(green * 255.0f + 0.5f), static_cast<uint8_t>(blue * 255.0f + 0.5f),
            alpha);
}

void colorToHsv(const Color& color, float& hue, float& saturation, float& value)
{
    const float red = static_cast<float>(color.r) / 255.0f;
    const float green = static_cast<float>(color.g) / 255.0f;
    const float blue = static_cast<float>(color.b) / 255.0f;
    const float maximum = red > green ? (red > blue ? red : blue) : (green > blue ? green : blue);
    const float minimum = red < green ? (red < blue ? red : blue) : (green < blue ? green : blue);
    const float delta = maximum - minimum;
    value = maximum;
    saturation = maximum > 0.0f ? delta / maximum : 0.0f;
    if (delta == 0.0f)
    {
        hue = 0.0f;
        return;
    }
    if (maximum == red) hue = (green - blue) / delta;
    else if (maximum == green)
        hue = 2.0f + (blue - red) / delta;
    else
        hue = 4.0f + (red - green) / delta;
    hue /= 6.0f;
    if (hue < 0.0f) hue += 1.0f;
}

// NaN and negatives read as 0; 65504 is the largest half float.
float cleanChannel(float value)
{
    return value > 0.0f ? (value < 65504.0f ? value : 65504.0f) : 0.0f;
}

// Unlike colorToHsv these keep the precision (and the range) of float channels.
void rgbToHsvF(const float* rgb, float& hue, float& saturation, float& value)
{
    const float red = rgb[0], green = rgb[1], blue = rgb[2];
    const float maximum = fmaxf(red, fmaxf(green, blue));
    const float delta = maximum - fminf(red, fminf(green, blue));
    value = maximum;
    saturation = maximum > 0.0f ? delta / maximum : 0.0f;
    hue = 0.0f;
    if (delta <= 0.0f) return;
    if (maximum == red) hue = (green - blue) / delta;
    else if (maximum == green)
        hue = 2.0f + (blue - red) / delta;
    else
        hue = 4.0f + (red - green) / delta;
    hue /= 6.0f;
    if (hue < 0.0f) hue += 1.0f;
}

void hsvToRgbF(float hue, float saturation, float value, float* rgb)
{
    const float scaled = (hue - floorf(hue)) * 6.0f;
    for (int i = 0; i < 3; ++i)
    {
        const float k = fmodf(static_cast<float>(5 - 2 * i) + scaled, 6.0f);
        rgb[i] = value - value * saturation * clamp(fminf(k, 4.0f - k), 0.0f, 1.0f);
    }
}

// Weights of the hue, white and black corners of the wheel's triangle at p.
void triangleWeights(const Vec2* corner, const Vec2& p, float* weight)
{
    const float ax = corner[0].x - corner[2].x, ay = corner[0].y - corner[2].y;
    const float bx = corner[1].x - corner[2].x, by = corner[1].y - corner[2].y;
    const float px = p.x - corner[2].x, py = p.y - corner[2].y;
    const float area = ax * by - ay * bx;
    weight[0] = (px * by - py * bx) / area;
    weight[1] = (ax * py - ay * px) / area;
    weight[2] = 1.0f - weight[0] - weight[1];
}

Vec2 closestInTriangle(const Vec2* corner, const Vec2& p)
{
    float weight[3];
    triangleWeights(corner, p, weight);
    if (weight[0] >= 0.0f && weight[1] >= 0.0f && weight[2] >= 0.0f) return p;
    Vec2 best = corner[0];
    float bestDistance = FLT_MAX;
    for (int i = 0; i < 3; ++i)
    {
        const Vec2& a = corner[i];
        const Vec2& b = corner[(i + 1) % 3];
        const float ex = b.x - a.x, ey = b.y - a.y;
        const float t = clamp(((p.x - a.x) * ex + (p.y - a.y) * ey) / (ex * ex + ey * ey), 0.0f,
                1.0f);
        const Vec2 q(a.x + ex * t, a.y + ey * t);
        const float distance = (p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y);
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = q;
        }
    }
    return best;
}

// The hue ring, with a one pixel fade on both edges.
void drawHueRing(DrawList& drawList, const Vec2& centre, float inner, float outer,
        const Rect& clip)
{
    const int segments = 96;
    const float radius[4] = { inner - 0.5f, inner + 0.5f, outer - 0.5f, outer + 0.5f };
    Vec2 previous[4];
    Color previousColor;
    for (int i = 0; i <= segments; ++i)
    {
        const float turn = static_cast<float>(i) / static_cast<float>(segments);
        const float x = cosf(turn * 6.2831853f), y = sinf(turn * 6.2831853f);
        const Color color = colorFromHsv(turn, 1.0f, 1.0f, 255u);
        Vec2 current[4];
        for (int r = 0; r < 4; ++r)
            current[r] = Vec2(centre.x + x * radius[r], centre.y + y * radius[r]);
        for (int r = 0; i > 0 && r < 3; ++r)
        {
            Color near = color, far = color, nearBefore = previousColor, farBefore = previousColor;
            if (r == 0) near.a = nearBefore.a = 0u;
            if (r == 2) far.a = farBefore.a = 0u;
            drawList.addTriangleGradient(previous[r], previous[r + 1], current[r + 1], nearBefore,
                    farBefore, far, clip);
            drawList.addTriangleGradient(previous[r], current[r + 1], current[r], nearBefore, far,
                    near, clip);
        }
        for (int r = 0; r < 4; ++r) previous[r] = current[r];
        previousColor = color;
    }
}

// A largura de cada componente de um widget de N: o que sobra da largura total
// depois dos espaçamentos, dividido por N.
float componentWidth(float total, float spacing, int components)
{
    if (components <= 1) return total;
    const float cell =
            (total - spacing * static_cast<float>(components - 1)) / static_cast<float>(components);
    return cell > 0.0f ? cell : 0.0f;
}
} // namespace

Context::PointerState::PointerState()
        : position(),
          previousPosition(),
          wheelX(0.0f),
          wheelY(0.0f),
          wheelControl(false),
          pressedControl(),
          pressedShift()
{
    for (uint32_t i = 0; i < 3u; ++i)
    {
        pressedPosition[i] = Vec2();
        releasedPosition[i] = Vec2();
        down[i] = false;
        pressed[i] = false;
        released[i] = false;
        pressedControl[i] = false;
        pressedShift[i] = false;
    }
}

// The kinds of ContextError::scope, in the order of kScopeNames.
enum ScopeKind
{
    ScopeWindow,
    ScopeChild,
    ScopeTabBar,
    ScopeTabItem,
    ScopeMultiSelect,
    ScopePopup,
    ScopeCombo,
    ScopeMenuBar,
    ScopeMenu,
    ScopeSubMenu,
    ScopeTooltip,
    ScopeDragPreview,
    ScopeDockSpace,
    ScopeDockPanel,
    ScopeVirtualList,
    ScopeVirtualTable,
    ScopeVirtualTree,
    ScopeTable,
    ScopePropertyRow,
    ScopeGroup,
    ScopeDisabled,
    ScopeId,
    ScopeItemFlag
};

struct Context::Scopes
{
    struct Entry
    {
        int kind = 0;
        char label[24] = {};
        // Depths of the style stacks when it opened.
        int colors = 0;
        int vars = 0;
        int fonts = 0;
        size_t wraps = 0u;
        size_t tabs = 0u;
        size_t repeats = 0u;
    };
    ct::Vector<Entry> stack;
    // What was told in the last frame and in this one: an error that lasts is told once.
    ct::Vector<uint64_t> before;
    ct::Vector<uint64_t> now;
    ContextError last;
    int count = 0;
    bool themeSet = false;
};

struct Context::DebugState
{
    struct Seen
    {
        unsigned roles = 0u;
        char label[24] = {};
    };
    static const int kCapacity = 256;
    static const int kPopups = kPopupStackSize + 3; // and the combo, the menu, the context menu

    DebugEntry ring[kCapacity];
    int head = 0;
    int count = 0;
    bool query = false;
    char pending[24] = {};
    ct::HashMap<WidgetId, Seen> seen;
    ct::HashMap<WidgetId, uint64_t> clashFrames;
    WidgetId active = InvalidWidgetId;
    WidgetId focused = InvalidWidgetId;
    WidgetId popups[kPopups] = {};
    int popupCount = 0;
    uint64_t topZ = 0u;

    void add(uint64_t frame, DebugEvent kind, WidgetId id)
    {
        DebugEntry& entry = ring[(head + count) % kCapacity];
        if (count < kCapacity) ++count;
        else
            head = (head + 1) % kCapacity;
        entry.frame = frame;
        entry.kind = kind;
        entry.id = id;
        const Seen* item = seen.find(id);
        for (int i = 0; i < 24; ++i) entry.label[i] = item ? item->label[i] : '\0';
    }
};

namespace
{
// Cut to the buffer, not in the middle of a UTF-8 sequence.
template<size_t N>
void copyName(char (&out)[N], StringView text)
{
    StringView::size_type size = text.size();
    if (size > N - 1u)
    {
        size = N - 1u;
        while (size > 0u && (static_cast<unsigned char>(text[size]) & 0xC0) == 0x80) --size;
    }
    for (StringView::size_type i = 0; i < N; ++i) out[i] = i < size ? text[i] : '\0';
}
} // namespace

struct Context::IdTool
{
    struct Level
    {
        WidgetId id = InvalidWidgetId;
        char name[32] = {};
    };
    static const int kLevels = 32;

    Level stack[kLevels];
    Level path[kLevels + 1];
    int pathCount = 0;
    Level item;
    WidgetId target = InvalidWidgetId;
    uint64_t usedFrame = 0u;
    uint64_t pickedFrame = 0u;
    bool picking = false;
    // The target was picked: the pointer does not change it.
    bool pinned = false;
    Rect targetBounds;
};

Context::Context(Backend& backend, TextProvider* textProvider)
        : backend_(backend),
          textProvider_(textProvider),
          theme_(),
          frame_(),
          pointer_(),
          layout_(),
          events_(),
          textEvents_(),
          windows_(),
          windowsById_(),
          windowButtons_(),
          listScrolls_(),
          textScrolls_(),
          colorPickers_(),
          childScrolls_(),
          gizmo2DStates_(),
          gizmo3DStates_(),
          dockSpaces_(),
          wheelAreas_(),
          wheelOrderCounter_(0u),
          windowOrder_(),
          idStack_(),
          focusOrder_(),
          focusWindows_(),
          focusSeen_(),
          childStack_(),
          virtualListStack_(),
          virtualTableStack_(),
          virtualTreeStack_(),
          dockPanelStack_(),
          toasts_(),
          undoStack_(),
          redoStack_(),
          dragDrop_(),
          frameDrawList_(),
          dragDropDrawList_(),
          toastDrawList_(),
          modalDrawList_(),
          drawData_(),
          currentWindow_(),
          focusedWindow_(),
          popupWindow_(),
          draggingWindow_(),
          resizingWindow_(),
          activeWidget_(InvalidWidgetId),
          activeWidgetAtFrameStart_(InvalidWidgetId),
          styleColorDepth_(0),
          styleVarDepth_(0),
          fontDepth_(0),
          activeWidgetEdited_(false),
          hotWidget_(InvalidWidgetId),
          elapsedSeconds_(0.0),
          disabledDepth_(0u),
          faderGrabOffset_(0.0f),
          lastItemId_(InvalidWidgetId),
          item_(),
          pointerWindowFrame_(0u),
          pointerWindowValid_(false),
          comboItemsSubmitted_(false),
          focusedWidget_(InvalidWidgetId),
          textInputWidget_(InvalidWidgetId),
          openCombo_(InvalidWidgetId),
          openMenu_(InvalidWidgetId),
          openContextMenu_(InvalidWidgetId),
          activeMenu_(InvalidWidgetId),
          menuWasOpenAtFrameStart_(false),
          menuPopupBoundsAtFrameStart_(),
          comboWasOpenAtFrameStart_(false),
          comboBoundsAtFrameStart_(),
          comboPopupBoundsAtFrameStart_(),
          comboBounds_(),
          comboPopupBounds_(),
          alignTextNext_(false),
          multiSelect_(),
          popups_(),
          popupDepth_(0),
          modalPopupWasOpenAtFrameStart_(false),
          popupContentIndex_(-1),
          popupContentDepth_(0),
          mainMenuBarWindow_(),
          mainMenuBarOpen_(false),
          comboContentOpen_(false),
          comboLayout_(),
          comboHeaderRect_(),
          comboContentClip_(),
          comboContentWidth_(0.0f),
          comboContentId_(InvalidWidgetId),
          comboVisibleItems_(0),
          comboContentWindow_(),
          comboDrawList_(),
          comboMeasuredId_(InvalidWidgetId),
          comboMeasured_(),
          comboFocusArmed_(false),
          comboFocusPending_(false),
          comboFocusBounds_(),
          comboJustOpened_(false),
          comboScrollbarVisible_(false),
          comboScrollbar_(),
          comboScrollThumb_(),
          comboScroll_(0.0f),
          comboMaxScroll_(0.0f),
          comboAdvanceHeader_(false),
          activeModalFrame_(0),
          openMenuFrame_(0),
          openComboFrame_(0),
          activeModal_(InvalidWidgetId),
          modalWindowId_(InvalidWidgetId),
          dragWidget_(InvalidWidgetId),
          activeDockSpace_(InvalidWidgetId),
          dockDragSpace_(InvalidWidgetId),
          dockDragTab_(InvalidWidgetId),
          textCursor_(0),
          frameNumber_(0),
          nextZOrder_(1),
          windowDragOffset_(),
          dockDragStart_(),
          menuBarBounds_(),
          menuPopupBounds_(),
          contextMenuAnchor_(),
          activeMenuBounds_(),
          menuBarCursorX_(0.0f),
          menuBarActive_(false),
          forceWindowBounds_(false),
          tables_(),
          table_(tables_),
          tableDepth_(0),
          tableResize_(),
          propertyRow_(),
          tableActive_(false),
          enabled_(true),
          propertyRowActive_(false),
          dragStartValue_(0.0f),
          dragStartX_(0.0f),
          dragStartNorm_(0.0f),
          tooltipDelay_(0.45f),
          lastPressSeconds_{ 0.0, 0.0, 0.0 },
          lastPressPosition_{ Vec2(), Vec2(), Vec2() },
          doubleClicked_{ false, false, false },
          doubleClickInterval_(0.30f),
          doubleClickDistance_(6.0f),
          hoverDelay_(0.45f),
          hoverDelayWidget_(InvalidWidgetId),
          hoverSeconds_(0.0f),
          hoverStationarySeconds_(0.0f),
          hoverStartPosition_(),
          tooltipHoverSeconds_(0.0f),
          tooltipPointerPosition_(),
          tooltipWidget_(InvalidWidgetId),
          plotPoints_(),
          plotBars_(),
          tooltipOpen_(false),
          tooltipLayout_(),
          tooltipOrigin_(),
          tooltipSize_(),
          tooltipDrawList_(),
          tooltipBoxDrawList_(),
          tooltipChildDepth_(0u),
          tooltipInTable_(false),
          dragPreviewOpen_(false),
          dragPreviewCustom_(false),
          dragPreviewSize_(),
          wantsKeyboard_(false),
          wantsTextInput_(false),
          backspacePressed_(false),
          enterPressed_(false),
          homePressed_(false),
          endPressed_(false),
          upPressed_(false),
          downPressed_(false),
          leftPressed_(false),
          rightPressed_(false),
          pageUpPressed_(false),
          pageDownPressed_(false),
          copyRequested_(false),
          pasteRequested_(false),
          escapePressed_(false),
          tabPressed_(false),
          tabShiftPressed_(false),
          tabConsumedByWidget_(false),
          keyPressed_(),
          keyControl_(),
          keyShift_(),
          tableOrder_(nullptr)
{
    events_.reserve(32);
    windows_.reserve(8);
    windowsById_.reserve(8);
    listScrolls_.reserve(8);
    comboScrolls_.reserve(8);
    textScrolls_.reserve(8);
    colorPickers_.reserve(8);
    childScrolls_.reserve(8);
    tabBars_.reserve(4);
    tabBarDepth_ = 0;
    tabContentDepth_ = 0;
    gizmo2DStates_.reserve(4);
    gizmo3DStates_.reserve(4);
    dockSpaces_.reserve(2);
    wheelAreas_.reserve(8);
    windowOrder_.reserve(8);
    idStack_.reserve(8);
    focusOrder_.reserve(32);
    focusWindows_.reserve(32);
    focusSeen_.reserve(32);
    childStack_.reserve(4);
    virtualListStack_.reserve(2);
    virtualTableStack_.reserve(2);
    virtualTreeStack_.reserve(2);
    dockPanelStack_.reserve(2);
    toasts_.reserve(4);
    undoStack_.reserve(32);
    redoStack_.reserve(32);
    for (uint32_t i = 0u; i < KeyCodeLimit; ++i)
    {
        keyPressed_[i] = false;
        keyControl_[i] = false;
        keyShift_[i] = false;
        keyReleased_[i] = false;
    }
    textEvents_.reserve(4);
    // Every list of the frame writes its geometry into frameDrawList_'s arrays
    // and keeps only its commands; endFrame then gathers commands, not vertices.
    // Windows get the same at creation (getOrCreateWindow).
    dragDropDrawList_.shareGeometry(frameDrawList_);
    toastDrawList_.shareGeometry(frameDrawList_);
    modalDrawList_.shareGeometry(frameDrawList_);
    comboDrawList_.shareGeometry(frameDrawList_);
    dialogScrimDrawList_.shareGeometry(frameDrawList_);
}

void Context::pushEvent(const Event& event)
{
    if (!enabled_) return;
    events_.push_back(event);
}

void Context::setEnabled(bool enabled)
{
    if (enabled_ == enabled) return;
    enabled_ = enabled;
    if (enabled_) return;
    events_.clear();
    pointer_ = PointerState();
    for (bool& down: keyDown_) down = false;
    for (bool& captured: pressCaptured_) captured = false;
    activeWidget_ = InvalidWidgetId;
    hotLastFrame_ = hotWidget_;
    hotWidget_ = InvalidWidgetId;
    focusedWidget_ = InvalidWidgetId;
    textInputWidget_ = InvalidWidgetId;
    preEdit_.clear();
    activeModal_ = InvalidWidgetId;
}

bool Context::enabled() const
{
    return enabled_;
}

void Context::beginFrame(const FrameInfo& frame)
{
    // Um ativo sem botão em baixo no fim do frame anterior deixou de ser submetido: larga-se.
    if (!pointer_.down[0] && !pointer_.down[1] && !pointer_.down[2])
    {
        activeWidget_ = InvalidWidgetId;
        dragWidget_ = InvalidWidgetId;
        draggingWindow_ = WindowHandle();
        resizingWindow_ = WindowHandle();
        tableResize_ = TableResizeState();
    }
    if (errorChecks_ != (scopes_ != nullptr))
    {
        delete scopes_;
        scopes_ = errorChecks_ ? new Scopes() : nullptr;
    }
    if (scopes_) scopes_->stack.clear();
    frame_ = frame;
    ++frameNumber_;
    if (textProvider_) textProvider_->newFrame();
    captureKeyboard_ = nextCaptureKeyboard_;
    captureMouse_ = nextCaptureMouse_;
    nextCaptureKeyboard_ = nextCaptureMouse_ = -1;
    // Only last frame's scroll areas decide who gets the wheel; older ones are
    // gone (their id changed or they stopped being submitted).
    if (!wheelAreas_.empty())
    {
        ct::Vector<WidgetId> stale;
        for (auto& entry: wheelAreas_)
            if (entry.value.frame + 1u < frameNumber_) stale.push_back(entry.key);
        for (WidgetId id: stale) wheelAreas_.erase(id);
    }
    elapsedSeconds_ += frame.deltaSeconds > 0.0f ? static_cast<double>(frame.deltaSeconds) : 0.0;
    pointerCursor_ = PointerCursor::Arrow;
    pointer_.wheelX = 0.0f;
    pointer_.wheelY = 0.0f;
    pointer_.wheelControl = false;
    for (uint32_t i = 0; i < 3u; ++i)
    {
        pointer_.pressed[i] = false;
        pointer_.released[i] = false;
        doubleClicked_[i] = false;
    }

    frameDrawList_.clear();
    dragDropDrawList_.clear();
    toastDrawList_.clear();
    foregroundDrawList_.clear();
    modalDrawList_.clear();
    tooltipDrawList_.clear();
    tooltipBoxDrawList_.clear();
    modalPopupDrawList_.clear();
    dialogScrimDrawList_.clear();
    comboDrawList_.clear();
    comboContentOpen_ = false;
    comboContentWindow_ = WindowHandle();
    mainMenuBarWindow_ = WindowHandle();
    mainMenuBarOpen_ = false;
    multiSelect_.active = false;
    multiSelect_.selected = Span<bool>();
    activeWidgetAtFrameStart_ = activeWidget_;
    if (activeWidget_ == InvalidWidgetId) activeWidgetEdited_ = false;
    alignTextNext_ = false;
    tooltipOpen_ = false;
    dragPreviewOpen_ = false;
    dragPreviewCustom_ = false;
    applySolidStyle(frameDrawList_);
    applySolidStyle(dragDropDrawList_);
    applySolidStyle(toastDrawList_);
    applySolidStyle(modalDrawList_);
    applySolidStyle(tooltipDrawList_);
    applySolidStyle(tooltipBoxDrawList_);
    applySolidStyle(modalPopupDrawList_);
    applySolidStyle(comboDrawList_);
    applySolidStyle(dialogScrimDrawList_);
    for (ct::Vector<ToastState>::size_type i = 0u; i < toasts_.size(); ++i)
    {
        if (toasts_[i].remaining > 0.0f)
        {
            toasts_[i].remaining -= frame_.deltaSeconds;
            if (toasts_[i].remaining < 0.0f) toasts_[i].remaining = 0.0f;
        }
    }
    for (ct::Vector<ToastState>::size_type i = toasts_.size(); i > 0u; --i)
        if (toasts_[i - 1u].remaining <= 0.0f) toasts_.erase(toasts_.begin() + (i - 1u));
    for (ct::SlotMap<WindowState>::iterator it = windows_.begin(); it != windows_.end(); ++it)
    {
        it->drawList.clear();
        it->overlayDrawList.clear();
        applySolidStyle(it->drawList);
        applySolidStyle(it->overlayDrawList);
    }
    hotLastFrame_ = hotWidget_;
    hotWidget_ = InvalidWidgetId;
    lastItemId_ = InvalidWidgetId;
    item_ = ItemStatus();
    disabledDepth_ = 0u;
    releaseUnsubmittedBlockers();
    // Retrato do início do frame: um clique que fecha o menu a meio do frame continua a ser do
    // menu.
    menuWasOpenAtFrameStart_ = openMenu_ != InvalidWidgetId ||
                               openContextMenu_ != InvalidWidgetId ||
                               subMenus_[0].open != InvalidWidgetId;
    menuPopupBoundsAtFrameStart_ = menuPopupBounds_;
    for (SubMenuLevel& level: subMenus_) level.boundsAtFrameStart = level.bounds;
    subMenuDepth_ = 0;
    menuKeys_.clear();
    menuBarKeys_.clear();
    comboWasOpenAtFrameStart_ = openCombo_ != InvalidWidgetId;
    comboBoundsAtFrameStart_ = comboBounds_;
    comboPopupBoundsAtFrameStart_ = comboPopupBounds_;
    dockTabListWasOpenAtFrameStart_ = dockTabListOpen_;
    dockTabListBoundsAtFrameStart_ = dockTabListBounds_;
    dockTabListOpen_ = false;
    for (int i = 0; i < popupDepth_; ++i)
    {
        popups_[i].wasOpenAtFrameStart = popups_[i].open;
        popups_[i].boundsAtFrameStart = popups_[i].bounds;
    }
    activeMenu_ = InvalidWidgetId;
    menuBarActive_ = false;
    childStack_.clear();
    virtualListStack_.clear();
    virtualTableStack_.clear();
    virtualTreeStack_.clear();
    dockPanelStack_.clear();
    activeDockSpace_ = InvalidWidgetId;
    tableActive_ = false;
    tableOrder_ = nullptr;
    tableDepth_ = 0;
    tableBase_ = 0;
    table_ = tables_;
    propertyRowActive_ = false;
    textFieldHadKeyboard_ = wantsTextInput_;
    wantsKeyboard_ = false;
    wantsTextInput_ = false;
    textInputRect_ = {};
    backspacePressed_ = false;
    enterPressed_ = false;
    homePressed_ = false;
    endPressed_ = false;
    upPressed_ = false;
    downPressed_ = false;
    leftPressed_ = false;
    rightPressed_ = false;
    pageUpPressed_ = false;
    pageDownPressed_ = false;
    copyRequested_ = false;
    pasteRequested_ = false;
    undoRequested_ = false;
    redoRequested_ = false;
    escapePressed_ = false;
    tabPressed_ = false;
    tabShiftPressed_ = false;
    tabConsumedByWidget_ = false;
    for (uint32_t i = 0u; i < KeyCodeLimit; ++i)
    {
        keyPressed_[i] = false;
        keyControl_[i] = false;
        keyShift_[i] = false;
        keyAlt_[i] = false;
        keySuper_[i] = false;
        keyReleased_[i] = false;
    }
    textEvents_.clear();
    overlapNext_ = false;
    overlapId_ = InvalidWidgetId;
    nextHoverDelay_ = -1.0f;
    hoverDelayItem_ = InvalidWidgetId;
    nextCharFilter_ = nullptr;
    charFilter_ = nullptr;
    voidMenuOpen_ = false;
    for (uint32_t i = 0u; i < KeyCodeLimit; ++i)
    {
        keyOwner_[i] = keyOwnerNext_[i];
        keyOwnerNext_[i] = InvalidWidgetId;
    }
    previousClaims_.swap(claims_);
    claims_.clear();
    consumeEvents();
    if (idTool_ && idTool_->picking) updateItemPicker();
    if (pointer_.pressed[buttonIndex(PointerButton::Left)]) focusPath_.clear();
    focusOrder_.clear();
    focusWindows_.clear();
    focusTabs_.clear();
    tabOrderStack_.clear();
    focusSeen_.clear();
    if (debug_) debug_->seen.clear();
    if (windowStep_ != 0) focusNextWindow(windowStep_);
    windowStep_ = 0;
    textInputTakesTab_ = false;
    navItems_.clear();
    treeRows_.clear();
    navKeysUsed_ = false;
    for (uint32_t i = 0u; i < 3u; ++i)
    {
        if (!pointer_.pressed[i]) continue;
        navVisible_ = false;
        const Vec2& at = pointer_.pressedPosition[i];
        pressCaptured_[i] = popupOwnerAt(at) || topWindowAt(at);
    }

    if (!textFieldHadKeyboard_)
    {
        if (shortcut(KeyCode::Z)) undo();
        else if (shortcut(KeyCode::Y) || shortcut(KeyCode::Z, true, true))
            redo();
    }

    const uint32_t leftButton = buttonIndex(PointerButton::Left);
    if (pointer_.pressed[leftButton] && activeModal_ == InvalidWidgetId)
    {
        const WindowHandle owner = popupOwnerAt(pointer_.pressedPosition[leftButton]);
        const WindowHandle target =
                owner ? owner : topWindowAt(pointer_.pressedPosition[leftButton]);
        const WindowState* targetWindow = windows_.get(target);
        if (modalWindowId_ == InvalidWidgetId ||
                (targetWindow && targetWindow->id == modalWindowId_))
            focusWindow(target);
    }
}

void Context::releaseUnsubmittedBlockers()
{
    // Um submenu que não foi submetido aberto no frame anterior já não está à
    // vista (o popup ou o menu dele fechou): deixa de bloquear o ponteiro, e as
    // bounds dele deixam de comer cliques.
    for (int i = 0; i < kSubMenuLevels; ++i)
    {
        if (subMenus_[i].open != InvalidWidgetId && subMenus_[i].frame + 1u < frameNumber_)
            closeSubMenus(i);
        if (subMenus_[i].open == InvalidWidgetId) subMenus_[i].bounds = Rect();
    }
    // frameNumber_ was just advanced: a blocker submitted during the previous
    // frame has frame + 1 == frameNumber_.
    if (activeModal_ != InvalidWidgetId && activeModalFrame_ + 1u < frameNumber_)
    {
        activeModal_ = InvalidWidgetId;
        activeWidget_ = InvalidWidgetId;
    }
    if (modalWindowId_ != InvalidWidgetId)
    {
        WindowHandle* handle = windowsById_.find(modalWindowId_);
        const WindowState* window = handle ? windows_.get(*handle) : nullptr;
        if (!window || !window->open || !windowSubmittedRecently(*window))
            modalWindowId_ = InvalidWidgetId;
    }
    if ((openMenu_ != InvalidWidgetId || openContextMenu_ != InvalidWidgetId) &&
            openMenuFrame_ + 1u < frameNumber_)
    {
        openMenu_ = InvalidWidgetId;
        openContextMenu_ = InvalidWidgetId;
        closeSubMenus();
        popupWindow_ = WindowHandle();
    }
    if (openCombo_ != InvalidWidgetId && openComboFrame_ + 1u < frameNumber_)
    {
        openCombo_ = InvalidWidgetId;
        popupWindow_ = WindowHandle();
    }
    // Um popup de conteúdo livre que deixou de ser submetido fecha-se: não há nada
    // no écra para o utilizador clicar.
    // Sem popups a bandeira também se repõe: um modal fechado pelo Escape esvazia a
    // pilha, e a bandeira ficava ligada e o teclado preso.
    modalPopupWasOpenAtFrameStart_ = false;
    if (popupDepth_ > 0)
    {
        modalPopupWasOpenAtFrameStart_ = anyPopupOpen() && popups_[popupDepth_ - 1].modal;
        for (int i = 0; i < popupDepth_;)
        {
            if (!popups_[i].open || popups_[i].frame + 1u < frameNumber_) closePopupAt(i);
            else
                ++i;
        }
        // Quem não foi submetido neste frame saiu (o closePopupAt já tirou os de
        // cima dele), e a pilha volta a ficar sem buracos.
    }
}

bool Context::windowSubmittedRecently(const WindowState& window) const
{
    // Submitted this frame, or last frame and not yet this one.
    return enabled_ && window.lastFrame + 1u >= frameNumber_;
}

const DrawData& Context::endFrame()
{
    if (scopes_)
    {
        closeScopesDownTo(0u);
        unwindStyle(0u);
        scopes_->before.swap(scopes_->now);
        scopes_->now.clear();
        scopes_->themeSet = false;
    }
    logFinish();
    navigateMenus();
    // Before the lists are gathered: the ring goes in the list of its item.
    if (navEnabled_)
    {
        if (tabPressed_) navVisible_ = true;
        navigate();
        drawNavRing();
    }
    // A barra de menu fica por cima das janelas, também para o ponteiro do frame seguinte.
    if (WindowState* bar = windows_.get(mainMenuBarWindow_)) bar->zOrder = nextZOrder_++;
    else
        menuBarStrip_ = 0.0f;
    ct::sort(windowOrder_.begin(), windowOrder_.end(),
            [this](WindowHandle a, WindowHandle b)
            {
                const WindowState* left = windows_.get(a);
                const WindowState* right = windows_.get(b);
                if (!left || !right) return left != nullptr;
                return left->zOrder < right->zOrder;
            });

    frameDrawList_.clearCommands();
    // Primeiro o conteúdo de todas as janelas, depois as sobreposições (menus, combos, tooltips).
    for (ct::Vector<WindowHandle>::size_type i = 0; i < windowOrder_.size(); ++i)
    {
        const WindowState* window = windows_.get(windowOrder_[i]);
        if (!window || !window->open) continue;
        if (window->id == modalWindowId_) frameDrawList_.append(dialogScrimDrawList_);
        frameDrawList_.append(window->drawList);
    }
    for (ct::Vector<WindowHandle>::size_type i = 0; i < windowOrder_.size(); ++i)
    {
        const WindowState* window = windows_.get(windowOrder_[i]);
        if (window && window->open)
        {
            frameDrawList_.append(window->overlayDrawList);
            if (windowOrder_[i] == comboContentWindow_) frameDrawList_.append(comboDrawList_);
        }
    }
    frameDrawList_.append(foregroundDrawList_);
    drawToasts();
    frameDrawList_.append(toastDrawList_);
    frameDrawList_.append(modalPopupDrawList_);
    frameDrawList_.append(modalDrawList_);
    // Above the modal ones too: the item that owns them may be inside one
    frameDrawList_.append(tooltipBoxDrawList_);
    frameDrawList_.append(tooltipDrawList_);
    if ((dragDrop_.flags & DragDropFlags::ExpireWithSource) != 0u && dragDrop_.sourceFrame != frameNumber_)
        cancelDragDrop();
    drawDragDropPreview();
    frameDrawList_.append(dragDropDrawList_);
    drawClickEffect();
    if (idTool_ && idTool_->picking) drawItemPicker();
    if (drawCursor_) drawPointerCursor();

    const uint32_t left = buttonIndex(PointerButton::Left);
    if (dragDrop_.armed && pointer_.released[left])
    {
        if (activeWidget_ == dragDrop_.widget) activeWidget_ = InvalidWidgetId;
        dragDrop_ = DragDropState();
    }
    advanceFocus();
    focusNextItem_ = false;
    activateNextItem_ = false;
    activatedItem_ = InvalidWidgetId;
    if (!wantsTextInput_ || focusedWidget_ != textInputWidget_) preEdit_.clear();

    clearStyleStacks();
    nextCollapsed_ = -1;

    currentWindow_ = WindowHandle();
    drawData_ = frameDrawList_.data(frame_.displaySize, frame_.dpiScale);
    frameStats_.vertices = static_cast<uint32_t>(drawData_.vertices.size());
    frameStats_.indices = static_cast<uint32_t>(drawData_.indices.size());
    frameStats_.commands = static_cast<uint32_t>(drawData_.commands.size());
    frameStats_.windows = 0u;
    for (ct::Vector<WindowHandle>::size_type i = 0; i < windowOrder_.size(); ++i)
    {
        const WindowState* window = windows_.get(windowOrder_[i]);
        if (window && window->open && window->lastFrame == frameNumber_) ++frameStats_.windows;
    }
    if (metricsFrame_ == frameNumber_)
        for (ct::Vector<WindowHandle>::size_type i = 0; i < windowOrder_.size(); ++i)
            if (WindowState* window = windows_.get(windowOrder_[i])) countDrawn(*window);
    if (frame_.deltaSeconds > 0.0f)
    {
        // The mean is of the time: of the rate, one very short frame would weigh for long.
        float& rate = frameStats_.framesPerSecond;
        const float before = rate > 0.0f ? 1.0f / rate : frame_.deltaSeconds;
        rate = 1.0f / (before + (frame_.deltaSeconds - before) * 0.05f);
    }
    const PointerCursor shape = drawCursor_ ? PointerCursor::None : pointerCursor_;
    if (shape != appliedPointerCursor_)
    {
        appliedPointerCursor_ = shape;
        backend_.setPointerCursor(shape);
    }
    if (debug_) debugEndFrame();
    if (idTool_ && idTool_->usedFrame != frameNumber_)
    {
        delete idTool_;
        idTool_ = nullptr;
    }
    return drawData_;
}

void Context::pushStyleColor(Color Theme::*field, const Color& color)
{
    if (!field || styleColorDepth_ >= kStyleStackSize) return;
    StyleColorPush& entry = styleColors_[styleColorDepth_++];
    entry.field = field;
    entry.previous = theme_.*field;
    theme_.*field = color;
}

void Context::popStyleColor(int count)
{
    if (scopes_ && count > styleColorDepth_ && !scopes_->themeSet)
        noteError(DebugEvent::Unopened, "style colour", "");
    while (count > 0 && styleColorDepth_ > 0)
    {
        --styleColorDepth_;
        const StyleColorPush& entry = styleColors_[styleColorDepth_];
        if (entry.field) theme_.*entry.field = entry.previous;
        --count;
    }
}

void Context::pushStyleVar(float Theme::*field, float value)
{
    if (!field || styleVarDepth_ >= kStyleStackSize) return;
    StyleVarPush& entry = styleVars_[styleVarDepth_++];
    entry.field = field;
    entry.previous = theme_.*field;
    theme_.*field = value;
}

void Context::popStyleVar(int count)
{
    if (scopes_ && count > styleVarDepth_ && !scopes_->themeSet)
        noteError(DebugEvent::Unopened, "style var", "");
    while (count > 0 && styleVarDepth_ > 0)
    {
        --styleVarDepth_;
        const StyleVarPush& entry = styleVars_[styleVarDepth_];
        if (entry.field) theme_.*entry.field = entry.previous;
        --count;
    }
}

void Context::pushFont(FontId font)
{
    // O push é sempre feito, mesmo de um id que não é de face nenhuma: um pop a
    // mais tirava da pilha uma face que ainda estava em uso (o texto de um id sem
    // face não se desenha, como antes disto existir).
    if (fontDepth_ >= kFontStackSize) return;
    FontPush& entry = fonts_[fontDepth_++];
    entry.font = theme_.font;
    entry.size = theme_.fontSize;
    theme_.font = font;
    // Cada face tem o seu tamanho de fabrico: sem isto a face nova sairia
    // esticada (ou encolhida) até ao tamanho que a face anterior pedia. Um
    // provider que não saiba dizê-lo deixa o tamanho como estava.
    const float baked = textProvider_ ? textProvider_->bakedSize(font) : 0.0f;
    if (baked > 0.0f) theme_.fontSize = baked;
}

void Context::popFont(int count)
{
    if (scopes_ && count > fontDepth_ && !scopes_->themeSet)
        noteError(DebugEvent::Unopened, "font", "");
    while (count > 0 && fontDepth_ > 0)
    {
        --fontDepth_;
        const FontPush& entry = fonts_[fontDepth_];
        theme_.font = entry.font;
        theme_.fontSize = entry.size;
        --count;
    }
}

void Context::clearStyleStacks()
{
    columnsStack_.clear();
    buttonRepeat_.clear();
    textWrapStack_.clear();
    itemFlagStack_.clear();
    itemFlagBits_ = 0u;
    // O pop repõe sempre o valor de antes; um push sem pop (ou um pop a mais) deixa
    // a pilha como estava, por isso não há aqui nada a corrigir além de a esvaziar.
    while (fontDepth_ > 0)
    {
        --fontDepth_;
        const FontPush& entry = fonts_[fontDepth_];
        theme_.font = entry.font;
        theme_.fontSize = entry.size;
    }
    while (styleColorDepth_ > 0)
    {
        --styleColorDepth_;
        const StyleColorPush& entry = styleColors_[styleColorDepth_];
        if (entry.field) theme_.*entry.field = entry.previous;
    }
    while (styleVarDepth_ > 0)
    {
        --styleVarDepth_;
        const StyleVarPush& entry = styleVars_[styleVarDepth_];
        if (entry.field) theme_.*entry.field = entry.previous;
    }
}

bool Context::beginWindow(StringView title, const Rect& initialBounds, bool* open)
{
    const WindowOptions options;
    return beginWindow(title, initialBounds, options, open);
}

bool Context::beginWindow(StringView title, const Rect& initialBounds, const WindowOptions& options,
        bool* open)
{
    const int8_t askedCollapsed = nextCollapsed_;
    nextCollapsed_ = -1;
    lastBegunCollapsed_ = false;
    if (!enabled_) return false;
    if (scopes_)
        for (size_t i = 0u; i < scopes_->stack.size(); ++i)
            if (scopes_->stack[i].kind == ScopeWindow) closeScopesDownTo(i);
    const WidgetId id = hashText(title);
    WindowState* window = getOrCreateWindow(id, title, initialBounds);
    if (!window) return false;
    if (window->title.size() != title.size() || memcmp(window->title.data(), title.data(), title.size()) != 0)
        window->title = String(title.data(), title.size());
    // The buttons of the title bar have no label of their own.
    if (debug_) debugLabel(title);

    window->showTitleBar = options.titleBar;
    window->showWindowControls = options.titleBar;
    window->allowMove = options.move;
    window->allowResize = options.resize;
    window->saveSettings = options.saveSettings;
    window->scroll = options.scroll;
    window->scrollsX = options.scrollX;
    window->hideScrollbar = options.hideScrollbar;
    window->autoResize = options.autoResize;
    window->inputs = options.inputs;
    window->raiseOnFocus = options.raiseOnFocus;
    window->scrollWithMouse = options.scrollWithMouse;
    window->navigation = options.navigation && options.navigationInputs;
    window->navigationFocus = options.navigation && options.navigationFocus;
    window->focusOnAppearing = options.focusOnAppearing;
    window->backgroundAlpha = options.backgroundAlpha;
    window->collapsible = options.collapsible;
    window->minimumSize = options.minimumSize;
    window->maximumSize = options.maximumSize;
    if (options.autoResize) window->allowResize = false;
    if (!options.raiseOnFocus) window->zOrder = 0u;
    if (options.fixedBounds) window->bounds = initialBounds;
    if (!options.saveSettings && window->lastFrame == 0u)
    {
        window->bounds = initialBounds;
        window->maximized = false;
        window->minimized = false;
    }

    if (forceWindowBounds_)
    {
        window->bounds = initialBounds;
        window->showWindowControls = false;
        window->showTitleBar = false;
        window->useClientArea = true;
        window->allowMove = false;
        window->allowResize = false;
    }
    else if (window->clampToViewport && frame_.displaySize.x > 0.0f && frame_.displaySize.y > 0.0f)
    {
        clampWindowToViewport(*window);
        window->clampToViewport = false;
    }

    if (!forceWindowBounds_) sizeWindow(*window, initialBounds, options);

    invalidatePointerWindow();

    if (open) window->open = *open;
    window->closable = open != nullptr;

    if (!window->open)
    {
        if (windowsById_[id] == focusedWindow_) focusedWindow_ = WindowHandle();
        if (open) *open = false;
        return false;
    }

    currentWindow_ = windowsById_[id];
    applySolidStyle(window->drawList);
    applySolidStyle(window->overlayDrawList);
    window->appeared = window->lastFrame == 0u || window->lastFrame + 1u < frameNumber_;
    window->lastFrame = frameNumber_;
    const WindowState* focused = windows_.get(focusedWindow_);
    if (window->inputs && window->focusOnAppearing &&
            (!focused || !focused->open || !windowSubmittedRecently(*focused)))
        focusWindow(currentWindow_);
    // One that comes back does not keep the focus it left with.
    if (window->appeared && !window->focusOnAppearing && focusedWindow_ == currentWindow_)
    {
        focusedWindow_ = WindowHandle();
        window->focused = false;
    }
    if (askedCollapsed >= 0 && window->showTitleBar)
    {
        const Condition condition = nextCollapsedCondition_;
        if (condition == Condition::Always ||
                (condition == Condition::Once && !window->conditionUsed) ||
                (condition == Condition::FirstUseEver && !window->conditionUsed &&
                        !window->loadedFromState) ||
                (condition == Condition::Appearing && window->appeared))
        {
            window->minimized = askedCollapsed != 0;
            window->conditionUsed = true;
            invalidatePointerWindow();
        }
    }
    drawWindow(*window);
    if (open) *open = window->open;
    if (!window->open || window->minimized)
    {
        lastBegunCollapsed_ = window->open;
        currentWindow_ = WindowHandle();
        idStack_.clear();
        layout_ = LayoutState();
        return false;
    }
    beginLayout(*window);
    beginWindowScroll(*window);
    idStack_.clear();
    idStack_.push_back(id);
    if (idTool_) idToolName(title);
    if (scopes_) openScope(ScopeWindow, title);
    return true;
}

bool Context::beginDialog(StringView title, bool& open, const Vec2& size)
{
    const WidgetId id = combineIds(hashText(title), 0x4449414c4f47ull);
    if (!open)
    {
        if (activeModal_ == id) activeModal_ = InvalidWidgetId;
        setModalWindow(title, false);
        return false;
    }

    bool popupTakesEscape = menuWasOpenAtFrameStart_ || comboWasOpenAtFrameStart_;
    for (int i = 0; i < popupDepth_; ++i)
        if (popups_[i].wasOpenAtFrameStart) popupTakesEscape = true;
    if (escapePressed_ && !popupTakesEscape)
    {
        open = false;
        activeModal_ = InvalidWidgetId;
        activeWidget_ = InvalidWidgetId;
        setModalWindow(title, false);
        return false;
    }

    const Rect viewport(0.0f, 0.0f, frame_.displaySize.x, frame_.displaySize.y);
    const float width = size.x > 0.0f ? size.x : 320.0f;
    const float height = size.y > 0.0f ? size.y : 200.0f;
    const Rect bounds((viewport.width - width) * 0.5f, (viewport.height - height) * 0.5f, width,
            height);

    dialogScrimDrawList_.addRectFilled(viewport, theme_.dialogScrim, viewport);

    forceWindowBounds_ = true;
    const bool opened = beginWindow(title, bounds, &open);
    forceWindowBounds_ = false;
    if (!opened)
    {
        setModalWindow(title, false);
        return false;
    }

    WindowState* window = currentWindow();
    if (window)
    {
        const TextMetrics titleMetrics = measureText(theme_.font, title, scaledFontSize());
        const Rect titleBar(bounds.x, bounds.y, bounds.width,
                titleMetrics.height + theme_.windowPadding * 1.5f);
        window->drawList.addRectFilled(titleBar, theme_.floatTitleBg, viewport);
        window->drawList.addRect(bounds, theme_.dialogBorder, viewport);
        drawText(window->drawList, theme_.font, title,
                Vec2(titleBar.x + theme_.windowPadding,
                        titleBar.y + (titleBar.height - titleMetrics.height) * 0.5f),
                scaledFontSize(), theme_.labelText, viewport);
        layout_.origin.y += titleBar.height;
        layout_.cursor.y += titleBar.height;
    }

    setModalWindow(title, true);
    raiseWindow(title, true);
    return true;
}

void Context::endDialog()
{
    endWindow();
}

Rect Context::workArea() const
{
    const float height = frame_.displaySize.y - menuBarStrip_;
    return Rect(0.0f, menuBarStrip_, frame_.displaySize.x, height > 0.0f ? height : 0.0f);
}

bool Context::beginMainWindow(StringView title, bool* open)
{
    forceWindowBounds_ = true;
    const bool opened = beginWindow(title, workArea(), open);
    forceWindowBounds_ = false;
    return opened;
}

void Context::setFontScale(float scale)
{
    if (!(scale >= 0.1f && scale <= 10.0f)) return;
    fontScale_ = scale;
}

void Context::setNextWindowCollapsed(bool collapsed, Condition condition)
{
    nextCollapsed_ = collapsed ? 1 : 0;
    nextCollapsedCondition_ = condition;
}

void Context::endWindow()
{
    if (scopes_) closeScope(ScopeWindow); // after a false begin there is none, and it is fine
    WindowState* window = currentWindow();
    if (window && !window->minimized) endWindowContent(*window);
    if (window && !window->minimized && window->allowResize)
    {
        const float gripSize = 12.0f;
        const Rect viewport(0.0f, 0.0f, frame_.displaySize.x, frame_.displaySize.y);
        const float right = window->bounds.x + window->bounds.width;
        const float bottom = window->bounds.y + window->bounds.height;
        window->drawList.addLine(Vec2(right - gripSize, bottom - 2.0f),
                Vec2(right - 2.0f, bottom - gripSize), theme_.borderColor, viewport, 1.0f);
        window->drawList.addLine(Vec2(right - gripSize * 0.55f, bottom - 2.0f),
                Vec2(right - 2.0f, bottom - gripSize * 0.55f), theme_.borderColor, viewport, 1.0f);
    }
    currentWindow_ = WindowHandle();
    idStack_.clear();
    layout_ = LayoutState();
}

void Context::pushId(uint64_t id)
{
    if (scopes_) openScope(ScopeId);
    const WidgetId parent = idStack_.empty() ? InvalidWidgetId : idStack_.back();
    idStack_.push_back(combineIds(parent, id));
    if (idTool_)
    {
        char number[32];
        snprintf(number, sizeof(number), id < 1000000u ? "%llu" : "%llx",
                static_cast<unsigned long long>(id));
        idToolName(number);
    }
}

void Context::maximizeWindow(StringView title)
{
    auto handle = windowsById_.find(hashText(title));
    WindowState* w = handle ? windows_.get(*handle) : nullptr;
    if (!w || !w->open || !w->showWindowControls) return;
    if (!w->hasRestoreBounds)
    {
        w->restoreBounds = w->bounds;
        w->hasRestoreBounds = true;
    }
    w->maximized = true;
    w->minimized = false;
    w->bounds = workArea();
    invalidatePointerWindow();
}

void Context::minimizeWindow(StringView title)
{
    auto handle = windowsById_.find(hashText(title));
    WindowState* w = handle ? windows_.get(*handle) : nullptr;
    if (!w || !w->open || !w->showWindowControls) return;
    w->minimized = true;
    invalidatePointerWindow();
}

bool Context::setWindowPosition(StringView title, const Vec2& position)
{
    auto handle = windowsById_.find(hashText(title));
    WindowState* w = handle ? windows_.get(*handle) : nullptr;
    if (!w) return false;
    if (w->maximized) restoreWindow(title);
    w->bounds.x = position.x;
    w->bounds.y = position.y;
    if (frame_.displaySize.x > 0.0f && frame_.displaySize.y > 0.0f) clampWindowToViewport(*w);
    invalidatePointerWindow();
    return true;
}

bool Context::setWindowSize(StringView title, const Vec2& size)
{
    auto handle = windowsById_.find(hashText(title));
    WindowState* w = handle ? windows_.get(*handle) : nullptr;
    if (!w || !(size.x > 0.0f) || !(size.y > 0.0f)) return false;
    if (w->maximized) restoreWindow(title);
    w->bounds.width = size.x;
    w->bounds.height = size.y;
    limitWindowSize(*w);
    invalidatePointerWindow();
    return true;
}

void Context::limitWindowSize(WindowState& window) const
{
    const Vec2& high = window.maximumSize;
    const Vec2& low = window.minimumSize;
    if (high.x > 0.0f && window.bounds.width > high.x) window.bounds.width = high.x;
    if (high.y > 0.0f && window.bounds.height > high.y) window.bounds.height = high.y;
    if (window.bounds.width < low.x) window.bounds.width = low.x;
    if (window.bounds.height < low.y) window.bounds.height = low.y;
}

void Context::sizeWindow(WindowState& window, const Rect& requested, const WindowOptions& options)
{
    if (!window.maximized)
    {
        if (window.autoResize && window.measured)
        {
            window.bounds.width = larger(window.contentSize.x, requested.width);
            window.bounds.height = larger(window.contentSize.y, requested.height);
            const Rect area = workArea();
            if (window.bounds.width > area.width) window.bounds.width = area.width;
            if (window.bounds.height > area.height) window.bounds.height = area.height;
        }
        limitWindowSize(window);
    }
    if (options.fixedBounds)
    {
        window.bounds.x = requested.x - window.bounds.width * options.pivot.x;
        window.bounds.y = requested.y - window.bounds.height * options.pivot.y;
    }
}

Rect Context::windowContentArea(const WindowState& window) const
{
    const float titleHeight = window.showTitleBar ? scaledTitleBarHeight() : 0.0f;
    const float padding = window.useClientArea ? 0.0f : theme_.windowPadding;
    const float width = window.bounds.width - padding * 2.0f - window.scrollbarWidth;
    const float height =
            window.bounds.height - titleHeight - padding * 2.0f - window.scrollbarHeight;
    return Rect(window.bounds.x + padding, window.bounds.y + titleHeight + padding,
            width > 0.0f ? width : 0.0f, height > 0.0f ? height : 0.0f);
}

Rect Context::scrollbarThumb(const Rect& bar, float contentSize, float offset, bool horizontal) const
{
    const float length = horizontal ? bar.width : bar.height;
    const float requested = length * length / contentSize;
    const float size = requested > theme_.scrollbarMinThumb ? requested : theme_.scrollbarMinThumb;
    const float travel = length - size;
    const float maximum = contentSize - length;
    const float at = travel > 0.0f && maximum > 0.0f ? travel * offset / maximum : 0.0f;
    return horizontal ? Rect(bar.x + at, bar.y, size, bar.height)
                      : Rect(bar.x, bar.y + at, bar.width, size);
}

void Context::dragScrollbar(const Rect& bar, const Rect& clip, WidgetId id, float contentSize,
        float& offset, bool horizontal)
{
    const uint32_t left = buttonIndex(PointerButton::Left);
    if (pointerPressedIn(intersect(bar, clip), left) && activeWidget_ == InvalidWidgetId)
        activeWidget_ = id;
    if (activeWidget_ != id) return;
    const Rect thumb = scrollbarThumb(bar, contentSize, offset, horizontal);
    const float length = horizontal ? bar.width : bar.height;
    const float half = (horizontal ? thumb.width : thumb.height) * 0.5f;
    const float at = horizontal ? pointer_.position.x - bar.x : pointer_.position.y - bar.y;
    const float travel = length - half * 2.0f;
    if (pointer_.down[left] && travel > 0.0f)
        offset = clamp((at - half) / travel, 0.0f, 1.0f) * (contentSize - length);
    if (pointer_.released[left]) activeWidget_ = InvalidWidgetId;
}

void Context::drawScrollbar(DrawList& drawList, const Rect& bar, const Rect& clip, float contentSize,
        float offset, bool horizontal, WidgetId id)
{
    paintScrollbar(drawList, bar, scrollbarThumb(bar, contentSize, offset, horizontal),
            theme_.inputBg, clip, id);
}

void Context::paintScrollbar(DrawList& drawList, const Rect& track, const Rect& thumb,
        const Color& trackColor, const Rect& clip, WidgetId id)
{
    if (debug_) debugSubmit(id, 8u);
    const float rounding = theme_.scrollbarRounding > 0.0f && theme_.scrollbarRounding < 1.0e4f
                                   ? theme_.scrollbarRounding
                                   : 0.0f;
    Rect inner = thumb;
    const float side = thumb.width < thumb.height ? thumb.width : thumb.height;
    float padding = theme_.scrollbarPadding > 0.0f ? theme_.scrollbarPadding : 0.0f;
    // At least a pixel of thumb stays.
    if (padding > (side - 1.0f) * 0.5f) padding = larger((side - 1.0f) * 0.5f, 0.0f);
    if (padding > 0.0f)
        inner = Rect(thumb.x + padding, thumb.y + padding, thumb.width - padding * 2.0f,
                thumb.height - padding * 2.0f);
    Color color = theme_.scrollbarThumb;
    if (id != InvalidWidgetId && activeWidget_ == id && theme_.scrollbarThumbActive.a != 0u)
        color = theme_.scrollbarThumbActive;
    else if (theme_.scrollbarThumbHovered.a != 0u && pointerOver(intersect(thumb, clip)))
        color = theme_.scrollbarThumbHovered;
    const Color& back = theme_.scrollbarTrack.a != 0u ? theme_.scrollbarTrack : trackColor;
    if (rounding > 0.0f)
    {
        drawList.addRectFilledRounded(track, rounding, back, clip);
        drawList.addRectFilledRounded(inner, rounding, color, clip);
        return;
    }
    drawList.addRectFilled(track, back, clip);
    drawList.addRectFilled(inner, color, clip);
}

float* Context::sidewaysWheel()
{
    if (pointer_.wheelX != 0.0f) return &pointer_.wheelX;
    return pointer_.wheelY != 0.0f && isKeyDown(KeyCode::Shift) ? &pointer_.wheelY : nullptr;
}

void Context::beginWindowScroll(WindowState& window)
{
    window.scrollbarWidth = 0.0f;
    window.scrollbarHeight = 0.0f;
    const Rect area = windowContentArea(window);
    const bool usable = window.measured && area.width > 0.0f && area.height > 0.0f;
    const float contentHeight = usable ? window.scrollSize.y : 0.0f;
    const float contentWidth = usable ? window.scrollSize.x : 0.0f;
    const bool hidden = window.hideScrollbar;
    const float barWidth = hidden ? 0.0f : theme_.scrollbarWidth * 0.65f;
    const float strip = hidden ? 0.0f : barWidth + theme_.padding * 0.5f;
    bool vertical = window.scroll && contentHeight - area.height > 0.5f;
    const bool horizontal =
            window.scrollsX && contentWidth - area.width + (vertical ? strip : 0.0f) > 0.5f;
    if (horizontal && window.scroll && contentHeight - area.height + strip > 0.5f) vertical = true;
    if (!vertical) window.scrollY = 0.0f;
    if (!horizontal) window.scrollX = 0.0f;
    if (!vertical && !horizontal) return;

    const Rect viewport(0.0f, 0.0f, frame_.displaySize.x, frame_.displaySize.y);
    const Rect body(window.bounds.x, area.y - theme_.windowPadding, window.bounds.width,
            area.height + theme_.windowPadding * 2.0f);
    const float viewWidth = area.width - (vertical ? strip : 0.0f);
    const float viewHeight = area.height - (horizontal ? strip : 0.0f);
    float* sideways = horizontal ? sidewaysWheel() : nullptr;
    const bool wheel = ownWheelArea(combineIds(window.id, 0x5748454c4cull), body, 0u,
                               window.scrollWithMouse && (vertical || sideways)) &&
                       window.scrollWithMouse && pointerOver(intersect(body, viewport));
    if (horizontal)
    {
        const Rect bar(area.x, area.y + area.height - barWidth, viewWidth, barWidth);
        const float maximum = contentWidth - viewWidth;
        window.scrollX = clamp(window.scrollX, 0.0f, maximum);
        if (!hidden)
            dragScrollbar(bar, viewport, combineIds(window.id, 0x5343524f4c4c58ull), contentWidth,
                    window.scrollX, true);
        if (wheel && sideways)
        {
            window.scrollX = clamp(window.scrollX - *sideways * scaledWidgetHeight(), 0.0f, maximum);
            *sideways = 0.0f;
        }
        if (!hidden)
            drawScrollbar(window.drawList, bar, viewport, contentWidth, window.scrollX, true,
                    combineIds(window.id, 0x5343524f4c4c58ull));
        window.scrollbarHeight = strip;
        layout_.origin.x -= window.scrollX;
        layout_.baseOriginX -= window.scrollX;
        layout_.cursor.x -= window.scrollX;
        layout_.fitRight = layout_.origin.x;
    }
    if (!vertical) return;
    const Rect bar(area.x + area.width - barWidth, area.y, barWidth, viewHeight);
    const float maximum = contentHeight - viewHeight;
    window.scrollY = clamp(window.scrollY, 0.0f, maximum);
    if (!hidden)
        dragScrollbar(bar, viewport, combineIds(window.id, 0x5343524f4c4cull), contentHeight,
                window.scrollY);
    if (wheel && pointer_.wheelY != 0.0f)
    {
        window.scrollY = clamp(window.scrollY - pointer_.wheelY * scaledWidgetHeight(), 0.0f,
                maximum);
        pointer_.wheelY = 0.0f;
    }
    if (!hidden)
        drawScrollbar(window.drawList, bar, viewport, contentHeight, window.scrollY, false,
                combineIds(window.id, 0x5343524f4c4cull));
    window.scrollbarWidth = strip;
    layout_.cursor.y -= window.scrollY;
    layout_.lineTop = layout_.cursor.y;
}

void Context::endWindowContent(WindowState& window)
{
    if (!window.scroll && !window.scrollsX && !window.autoResize) return;
    // A child or a popup left open has swapped the layout: keep the last measure.
    if (!childStack_.empty() || !layout_.hasExtent)
    {
        if (childStack_.empty()) window.contentSize = window.scrollSize = Vec2();
        window.measured = childStack_.empty() || window.measured;
        window.scrollRequest = -1.0f;
        window.scrollRequestX = -1.0f;
        return;
    }
    const Rect area = windowContentArea(window);
    const float frameHeight = window.bounds.height - area.height;
    const float padding = window.useClientArea ? 0.0f : theme_.windowPadding;
    const float contentHeight = layout_.contentExtent.y + window.scrollY - area.y;
    const float contentWidth = larger(layout_.fitRight + window.scrollX - area.x, 0.0f);
    float width = contentWidth + padding * 2.0f + window.scrollbarWidth;
    if (window.autoResize && window.showTitleBar)
    {
        const float buttons = (window.closable ? 1.0f : 0.0f) +
                              (window.showMinimizeButton ? 1.0f : 0.0f) +
                              (window.showMaximizeButton ? 1.0f : 0.0f);
        const float title =
                measureText(theme_.font, visibleLabel(window.title), scaledFontSize()).width +
                theme_.windowPadding * 2.0f +
                scaledTitleBarHeight() * (buttons + (window.collapsible ? 1.0f : 0.0f));
        width = larger(width, title);
    }
    // Whole pixels: text widths are fractions and the edge must not shimmer.
    window.contentSize = Vec2(ceilf(width), ceilf(contentHeight + frameHeight));
    window.scrollSize = Vec2(contentWidth, window.contentSize.y - frameHeight);
    window.measured = true;
    if (window.scrollRequest >= 0.0f) window.scrollY = window.scrollRequest;
    window.scrollRequest = -1.0f;
    window.scrollY = clamp(window.scrollY, 0.0f, larger(contentHeight - area.height, 0.0f));
    if (window.scrollRequestX >= 0.0f) window.scrollX = window.scrollRequestX;
    window.scrollRequestX = -1.0f;
    window.scrollX = clamp(window.scrollX, 0.0f, larger(contentWidth - area.width, 0.0f));
}

bool Context::windowIsScrollTarget() const
{
    const WindowState* window = currentWindow();
    return window && window->scroll && childStack_.empty() && dockPanelStack_.empty();
}

float Context::scrollY() const
{
    if (windowIsScrollTarget()) return currentWindow()->scrollY;
    if (childStack_.empty()) return 0.0f;
    const ChildScrollState* scroll = childScrolls_.find(childStack_.back().id);
    return scroll ? scroll->offset : 0.0f;
}

float Context::maximumScrollY() const
{
    float hidden = 0.0f;
    if (windowIsScrollTarget())
    {
        const WindowState* window = currentWindow();
        if (window->measured) hidden = window->contentSize.y - window->bounds.height;
    }
    else if (!childStack_.empty())
    {
        const ChildScrollState* scroll = childScrolls_.find(childStack_.back().id);
        if (scroll) hidden = scroll->contentHeight - childStack_.back().content.height;
    }
    return hidden > 0.5f ? hidden : 0.0f;
}

void Context::setScrollY(float offset)
{
    if (!(offset >= 0.0f)) offset = 0.0f;
    if (windowIsScrollTarget()) currentWindow()->scrollRequest = offset;
    else if (!childStack_.empty())
    {
        ChildScrollState* scroll = childScrolls_.find(childStack_.back().id);
        if (scroll) scroll->request = offset;
    }
}

bool Context::windowScrollsX() const
{
    const WindowState* window = currentWindow();
    return window && window->scrollsX && childStack_.empty() && dockPanelStack_.empty();
}

float Context::scrollX() const
{
    if (windowScrollsX()) return currentWindow()->scrollX;
    if (childStack_.empty()) return 0.0f;
    const ChildScrollState* scroll = childScrolls_.find(childStack_.back().id);
    return scroll ? scroll->offsetX : 0.0f;
}

float Context::maximumScrollX() const
{
    float hidden = 0.0f;
    if (windowScrollsX())
    {
        const WindowState* window = currentWindow();
        if (window->measured) hidden = window->scrollSize.x - windowContentArea(*window).width;
    }
    else if (!childStack_.empty() && childStack_.back().scrollsX)
    {
        const ChildScrollState* scroll = childScrolls_.find(childStack_.back().id);
        if (scroll) hidden = scroll->contentWidth - childStack_.back().content.width;
    }
    return hidden > 0.5f ? hidden : 0.0f;
}

void Context::setScrollX(float offset)
{
    if (!(offset >= 0.0f)) offset = 0.0f;
    if (windowScrollsX()) currentWindow()->scrollRequestX = offset;
    else if (!childStack_.empty() && childStack_.back().scrollsX)
    {
        ChildScrollState* scroll = childScrolls_.find(childStack_.back().id);
        if (scroll) scroll->requestX = offset;
    }
}

void Context::scrollToItem(float ratio)
{
    const bool ofWindow = windowIsScrollTarget();
    if (!ofWindow && childStack_.empty()) return;
    const Rect view = ofWindow ? windowContentArea(*currentWindow()) : childStack_.back().content;
    const Rect item = layout_.hasLastItem ? layout_.lastItem
                                          : Rect(layout_.cursor.x, layout_.cursor.y, 0.0f, 0.0f);
    setScrollY(item.y - view.y + scrollY() -
               (view.height - item.height) * clamp(ratio, 0.0f, 1.0f));
}

void Context::restoreWindow(StringView title)
{
    auto handle = windowsById_.find(hashText(title));
    WindowState* w = handle ? windows_.get(*handle) : nullptr;
    if (!w || !w->showWindowControls) return;
    if (w->hasRestoreBounds) w->bounds = w->restoreBounds;
    w->hasRestoreBounds = false;
    w->maximized = false;
    w->minimized = false;
    invalidatePointerWindow();
}

void Context::setWindowButtons(StringView title, bool minimize, bool maximize)
{
    const WidgetId id = hashText(title);
    const uint8_t mask = static_cast<uint8_t>((minimize ? 1u : 0u) | (maximize ? 2u : 0u));
    windowButtons_.put(id, mask);

    WindowHandle* handle = windowsById_.find(id);
    WindowState* window = handle ? windows_.get(*handle) : nullptr;
    if (!window) return;
    window->showMinimizeButton = minimize;
    window->showMaximizeButton = maximize;
}

void Context::raiseWindow(StringView title, bool focus)
{
    WindowHandle* handle = windowsById_.find(hashText(title));
    WindowState* window = handle ? windows_.get(*handle) : nullptr;
    if (!window || !window->open) return;
    window->zOrder = nextZOrder_++;
    // Quem está debaixo do ponteiro mudou: a resposta do windowAtPointer() deste
    // frame já não vale (ver pointerWindow_).
    invalidatePointerWindow();
    if (focus)
    {
        window->focused = true;
        focusedWindow_ = *handle;
    }
}

void Context::setModalWindow(StringView title, bool modal)
{
    const WidgetId id = hashText(title);
    if (modal) modalWindowId_ = id;
    else if (modalWindowId_ == id)
        modalWindowId_ = InvalidWidgetId;
}

// The "all windows" operations act on the windows on screen: a window the
// application stopped submitting keeps its WindowState but is not drawn,
// and must not take a tile/cascade slot.
void Context::maximizeAllWindows()
{
    for (auto h: windowOrder_)
    {
        auto w = windows_.get(h);
        if (w && w->open && windowSubmittedRecently(*w)) maximizeWindow(w->title);
    }
}
void Context::restoreAllWindows()
{
    for (auto h: windowOrder_)
    {
        auto w = windows_.get(h);
        if (w && w->open && windowSubmittedRecently(*w)) restoreWindow(w->title);
    }
}
void Context::minimizeAllWindows()
{
    for (auto h: windowOrder_)
    {
        auto w = windows_.get(h);
        if (w && w->open && w->showWindowControls && windowSubmittedRecently(*w))
            w->minimized = true;
    }
}
void Context::tileAllWindows()
{
    int count = 0;
    for (auto h: windowOrder_)
    {
        auto w = windows_.get(h);
        if (w && w->open && w->showWindowControls && windowSubmittedRecently(*w)) ++count;
    }
    if (!count) return;
    const int columns = static_cast<int>(ceilf(sqrtf(static_cast<float>(count))));
    const int rows = (count + columns - 1) / columns;
    int i = 0;
    for (auto h: windowOrder_)
    {
        auto w = windows_.get(h);
        if (!w || !w->open || !w->showWindowControls || !windowSubmittedRecently(*w)) continue;
        if (!w->hasRestoreBounds)
        {
            w->restoreBounds = w->bounds;
            w->hasRestoreBounds = true;
        }
        w->maximized = false;
        w->minimized = false;
        const Rect area = workArea();
        w->bounds = Rect(area.x + (i % columns) * area.width / columns,
                area.y + (i / columns) * area.height / rows, area.width / columns,
                area.height / rows);
        ++i;
    }
}
void Context::cascadeWindows()
{
    int i = 0;
    for (auto h: windowOrder_)
    {
        auto w = windows_.get(h);
        if (!w || !w->open || !w->showWindowControls || !windowSubmittedRecently(*w)) continue;
        if (!w->hasRestoreBounds)
        {
            w->restoreBounds = w->bounds;
            w->hasRestoreBounds = true;
        }
        w->maximized = false;
        w->minimized = false;
        const float offset = (i++ % 8) * 24.f;
        const Rect area = workArea();
        w->bounds = Rect(area.x + offset, area.y + offset, area.width * .65f, area.height * .65f);
    }
}

void Context::pushId(StringView id)
{
    pushId(hashText(id));
    if (scopes_ && !scopes_->stack.empty()) copyName(scopes_->stack.back().label, id);
    if (idTool_) idToolName(id);
}

void Context::popId()
{
    if (scopes_ && !closeScope(ScopeId)) return;
    if (!idStack_.empty()) idStack_.pop_back();
}

void Context::setTheme(const Theme& theme)
{
    theme_ = theme;
    // Um tema novo invalida a pilha: o valor que ela guarda já não é o do tema (e
    // o do fontDepth_ também não: o tamanho a repor era o do tema antigo).
    styleColorDepth_ = 0;
    styleVarDepth_ = 0;
    fontDepth_ = 0;
    if (scopes_) scopes_->themeSet = true;
}

const Theme& Context::theme() const
{
    return theme_;
}

Theme& Context::theme()
{
    return theme_;
}

void Context::setNextFrameWantCaptureKeyboard(bool want)
{
    nextCaptureKeyboard_ = want ? 1 : 0;
}

void Context::setNextFrameWantCaptureMouse(bool want)
{
    nextCaptureMouse_ = want ? 1 : 0;
}

bool Context::wantsPointer() const
{
    if (captureMouse_ >= 0) return captureMouse_ != 0;
    return activeModal_ != InvalidWidgetId || activeWidget_ != InvalidWidgetId ||
           hotWidget_ != InvalidWidgetId;
}

bool Context::capturesPointer() const
{
    if (captureMouse_ >= 0) return captureMouse_ != 0;
    if (!enabled_) return false;
    if (wantsPointer() || menuWasOpenAtFrameStart_ || comboWasOpenAtFrameStart_ || anyPopupOpen())
        return true;
    for (uint32_t i = 0u; i < 3u; ++i)
        if (pointer_.down[i]) return pressCaptured_[i];
    return static_cast<bool>(topWindowAt(pointer_.position));
}

bool Context::wantsKeyboard() const
{
    return captureKeyboard_ >= 0 ? captureKeyboard_ != 0 : wantsKeyboard_;
}

bool Context::wantsTextInput() const
{
    return wantsTextInput_;
}

void Context::pushUndo(StringView label, ct::Function<void()> undoCallback,
        ct::Function<void()> redoCallback)
{
    if (!undoCallback || !redoCallback) return;
    UndoState entry;
    entry.label = String(label.data(), label.size());
    entry.undo = undoCallback;
    entry.redo = redoCallback;
    undoStack_.push_back(entry);
    redoStack_.clear();
    historyTouched_ = true;
}

bool Context::undo()
{
    if (undoStack_.empty()) return false;
    UndoState entry = undoStack_.back();
    undoStack_.pop_back();
    historyTouched_ = false;
    entry.undo();
    // A callback that recorded an action of its own (pushUndo clears redo) has
    // already said what redo means now; pushing this entry on top of that would
    // offer to re-apply what it just undid.
    if (!historyTouched_) redoStack_.push_back(entry);
    return true;
}

bool Context::redo()
{
    if (redoStack_.empty()) return false;
    UndoState entry = redoStack_.back();
    redoStack_.pop_back();
    historyTouched_ = false;
    entry.redo();
    if (!historyTouched_) undoStack_.push_back(entry);
    return true;
}

bool Context::canUndo() const
{
    return !undoStack_.empty();
}

bool Context::canRedo() const
{
    return !redoStack_.empty();
}

void Context::clearUndoHistory()
{
    undoStack_.clear();
    redoStack_.clear();
    historyTouched_ = true;
}

bool Context::pressedWithShift(PointerButton button) const
{
    const unsigned index = buttonIndex(button);
    return index < sizeof(pointer_.pressedShift) / sizeof(pointer_.pressedShift[0]) &&
           pointer_.pressedShift[index];
}

bool Context::setClipboardText(StringView text)
{
    return backend_.setClipboardText(text);
}

bool Context::isKeyPressed(KeyCode key) const
{
    if (activeModal_ != InvalidWidgetId || menuWasOpenAtFrameStart_ || windowBlockedByModal() ||
            modalPopupWasOpenAtFrameStart_)
        return false; // a modal/open menu owns the keyboard this frame - see shortcut()
    const uint32_t index = static_cast<uint32_t>(key);
    return index < KeyCodeLimit && keyPressed_[index];
}

bool Context::isKeyDown(KeyCode key) const
{
    if (activeModal_ != InvalidWidgetId || menuWasOpenAtFrameStart_ || windowBlockedByModal() ||
            modalPopupWasOpenAtFrameStart_)
        return false;
    const uint32_t index = static_cast<uint32_t>(key);
    return index < KeyCodeLimit && keyDown_[index];
}

int Context::keyPressedAmount(KeyCode key, float delay, float interval) const
{
    if (activeModal_ != InvalidWidgetId || menuWasOpenAtFrameStart_ || windowBlockedByModal() ||
            modalPopupWasOpenAtFrameStart_)
        return 0;
    const uint32_t index = static_cast<uint32_t>(key);
    if (index >= KeyCodeLimit) return 0;
    if (keyDownFrame_[index] == frameNumber_) return 1;
    if (!keyDown_[index] || !(frame_.deltaSeconds > 0.0f)) return 0;
    const double now = elapsedSeconds_ - keyDownAt_[index];
    const double before = now - static_cast<double>(frame_.deltaSeconds);
    const double first = delay > 0.0f ? static_cast<double>(delay) : 0.0;
    if (now < first) return 0;
    const bool news = before < first;
    if (!(interval > 0.0f)) return news ? 1 : 0;
    const double step = static_cast<double>(interval);
    const double count = floor((now - first) / step) - (news ? -1.0 : floor((before - first) / step));
    return count < 1000.0 ? static_cast<int>(count) : 1000;
}

bool Context::isKeyReleased(KeyCode key) const
{
    // Not hidden by a modal: who saw the key go down has to see it come up.
    const uint32_t index = static_cast<uint32_t>(key);
    return index < KeyCodeLimit && keyReleased_[index];
}

bool Context::isPointerButtonDown(PointerButton button) const
{
    return pointer_.down[buttonIndex(button)];
}

Vec2 Context::pointerPosition() const
{
    return pointer_.position;
}

Vec2 Context::pointerPressedPosition(PointerButton button) const
{
    return pointer_.pressedPosition[buttonIndex(button)];
}

Vec2 Context::pointerContentPosition() const
{
    return toContentSpace(pointer_.position);
}

Vec2 Context::pointerPressedContentPosition(PointerButton button) const
{
    return toContentSpace(pointer_.pressedPosition[buttonIndex(button)]);
}

bool Context::isMenuOpen() const
{
    return menuWasOpenAtFrameStart_;
}

bool Context::shortcut(KeyCode key, bool control, bool shift) const
{
    if (!shortcutPressed(key, control, shift)) return false;
    const WidgetId owner = keyOwner_[static_cast<uint32_t>(key)];
    return owner == InvalidWidgetId || owner == item_.id;
}

bool Context::shortcutPressed(KeyCode key, bool control, bool shift) const
{
    // A dropdown/context menu or a modal dialog is on screen and gets first
    // say over the keyboard, same as it already does over the pointer (see
    // pointerBlockedByOpenPopup) - otherwise a caller's F5/Ctrl+S-style
    // shortcut() call, which every widget submits unconditionally every
    // frame (Toolbar::draw does, at the bottom, regardless of what else is
    // open), would still fire while the user is navigating a menu with
    // that same key combination free for something else. Uses the same
    // frame-start snapshot as pointerBlockedByOpenPopup: a menu that closes
    // via a key this same frame (Escape) must still win that frame.
    if (activeModal_ != InvalidWidgetId || menuWasOpenAtFrameStart_ || windowBlockedByModal())
        return false;
    // Um popup modal é dono do teclado (como no isKeyPressed); o corpo dele, esse,
    // continua a ter os seus atalhos.
    const bool insideModalPopup = popupContentIndex_ >= 0 && popups_[popupContentIndex_].modal;
    if (modalPopupWasOpenAtFrameStart_ && !insideModalPopup) return false;
    const uint32_t index = static_cast<uint32_t>(key);
    return index < KeyCodeLimit && keyPressed_[index] && keyControl_[index] == control &&
           keyShift_[index] == shift;
}

bool Context::shortcut(KeyCode key, bool control, bool shift, bool alt, bool super) const
{
    if (!shortcut(key, control, shift)) return false;
    const uint32_t index = static_cast<uint32_t>(key);
    return keyAlt_[index] == alt && keySuper_[index] == super;
}

bool Context::shortcut(KeyCode key, ShortcutRoute route, bool control, bool shift, bool alt,
        bool super)
{
    const uint32_t index = static_cast<uint32_t>(key);
    if (index >= KeyCodeLimit) return false;
    if (route != ShortcutRoute::Always)
    {
        const uint32_t chord = index | (control ? 1u << 16 : 0u) | (shift ? 1u << 17 : 0u) |
                               (alt ? 1u << 18 : 0u) | (super ? 1u << 19 : 0u);
        if (!claimShortcut(chord, route)) return false;
        if (keyOwner_[index] != InvalidWidgetId && keyOwner_[index] != item_.id) return false;
    }
    return shortcutPressed(key, control, shift) && keyAlt_[index] == alt &&
           keySuper_[index] == super;
}

bool Context::claimShortcut(uint32_t chord, ShortcutRoute route)
{
    if (windowBlockedByModal()) return false;
    const WindowState* window = currentWindow();
    const bool popup = popupContentIndex_ >= 0;
    ShortcutClaim mine;
    mine.chord = chord;
    mine.score = 1;
    mine.window = currentWindow_;
    mine.needsFocus = false;
    mine.location = combineIds(
            combineIds(window ? window->id : 1u,
                    childStack_.empty() ? InvalidWidgetId : childStack_.back().id),
            static_cast<uint64_t>(popupContentIndex_ + 1));
    if (route == ShortcutRoute::Focused)
    {
        if (!popup)
        {
            if (!window || currentWindow_ != focusedWindow_ ||
                    childStack_.size() > focusPath_.size())
                return false;
            for (size_t i = 0u; i < childStack_.size(); ++i)
                if (childStack_[i].id != focusPath_[i]) return false;
        }
        mine.score = 100 + static_cast<int>(childStack_.size()) + (popup ? 50 : 0);
        mine.needsFocus = !popup;
    }

    bool wins = true;
    for (const ShortcutClaim& claim: previousClaims_)
        if (claim.chord == chord && claim.location != mine.location && claim.score >= mine.score &&
                (!claim.needsFocus || claim.window == focusedWindow_))
            wins = false;
    for (ShortcutClaim& claim: claims_)
    {
        if (claim.chord != chord) continue;
        if (claim.location != mine.location && claim.score >= mine.score) wins = false;
        if (mine.score > claim.score) claim = mine;
        return wins;
    }
    claims_.push_back(mine);
    return wins;
}

void Context::setItemKeyOwner(KeyCode key)
{
    const uint32_t index = static_cast<uint32_t>(key);
    if (index >= KeyCodeLimit || item_.id == InvalidWidgetId || !(item_.hovered || item_.active))
        return;
    keyOwner_[index] = keyOwnerNext_[index] = item_.id;
}

bool Context::isPointerClicked(PointerButton button) const
{
    return pointer_.pressed[buttonIndex(button)];
}

bool Context::isPointerReleased(PointerButton button) const
{
    return pointer_.released[buttonIndex(button)];
}

bool Context::isPointerDragging(PointerButton button, float threshold) const
{
    const uint32_t index = buttonIndex(button);
    const float distance = threshold >= 0.0f ? threshold : 6.0f;
    return pointer_.down[index] && dragDistanceSquared_[index] >= distance * distance;
}

Vec2 Context::pointerDragDelta(PointerButton button, float threshold) const
{
    const uint32_t index = buttonIndex(button);
    const float distance = threshold >= 0.0f ? threshold : 6.0f;
    if ((!pointer_.down[index] && !pointer_.released[index]) ||
            dragDistanceSquared_[index] < distance * distance)
        return Vec2();
    const Vec2& end = pointer_.released[index] && !pointer_.down[index]
                              ? pointer_.releasedPosition[index]
                              : pointer_.position;
    return Vec2(end.x - pointer_.pressedPosition[index].x,
            end.y - pointer_.pressedPosition[index].y);
}

bool Context::button(StringView labelText, const Rect& bounds)
{
    const TextMetrics metrics = measureText(theme_.font, visibleLabel(labelText), scaledFontSize());
    return buttonImpl(labelText, bounds, metrics);
}

void Context::pushButtonRepeat(bool repeat)
{
    buttonRepeat_.push_back(repeat);
}

void Context::popButtonRepeat()
{
    if (!buttonRepeat_.empty()) buttonRepeat_.pop_back();
}

bool Context::repeatClick(WidgetId id, const Rect& rect, const Rect& clip, bool clicked)
{
    if (buttonRepeat_.empty() || !buttonRepeat_.back()) return clicked;
    const uint32_t left = buttonIndex(PointerButton::Left);
    const Rect visible = intersect(rect, clip);
    bool fires = clicked && !pointer_.released[left];
    if (pointer_.pressed[left] && !item_.disabled &&
            contains(visible, pointer_.pressedPosition[left]) &&
            (activeWidget_ == id || pointer_.released[left]))
    {
        // A press and its release inside one frame count once.
        fires = activeWidget_ == id || clicked;
        repeatAt_ = elapsedSeconds_ + buttonRepeatDelay_;
    }
    else if (activeWidget_ == id && pointer_.down[left] && elapsedSeconds_ >= repeatAt_ &&
             contains(visible, pointer_.position))
    {
        fires = true;
        repeatAt_ = elapsedSeconds_ + buttonRepeatInterval_;
    }
    item_.clicked = fires;
    return fires;
}

bool Context::buttonImpl(StringView labelText, const Rect& bounds, const TextMetrics& metrics)
{
    WindowState* window = currentWindow();
    if (!window) return false;

    const WidgetId id = makeWidgetId(labelText);
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList) return false;
    const StringView text = visibleLabel(labelText);
    const bool hovered = itemHovered(rect, clip, id);
    const bool clicked = repeatClick(id, rect, clip, itemClicked(rect, clip, id));
    if (!logOut_ && outOfView(rect, clip)) return clicked;
    const Color background = hovered ? theme_.buttonHovered : theme_.buttonBackground;
    drawFrame(*drawList, rect, background, hovered ? theme_.inputBorderHover : theme_.buttonBorder,
            theme_.borderRadius, clip);

    const Vec2 textPosition(rect.x + (rect.width - metrics.width) * 0.5f,
            rect.y + (rect.height - metrics.height) * 0.5f);
    decorateLog("[ ", " ]");
    drawText(*drawList, theme_.font, text, textPosition, scaledFontSize(), theme_.buttonText, clip);
    return clicked;
}

bool Context::smallButton(StringView labelText, const Rect& bounds)
{
    const float fontSize = scaledFontSize() * 0.82f;
    const TextMetrics metrics = measureText(theme_.font, visibleLabel(labelText), fontSize);
    return smallButtonImpl(labelText, bounds, metrics, fontSize);
}

bool Context::smallButtonImpl(StringView labelText, const Rect& bounds, const TextMetrics& metrics,
        float fontSize)
{
    WindowState* window = currentWindow();
    if (!window) return false;
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList || rect.width <= 0.0f || rect.height <= 0.0f) return false;
    const StringView text = visibleLabel(labelText);
    const WidgetId id = combineIds(makeWidgetId(labelText), 0x534d414c4c42544eull);
    const bool hovered = itemHovered(rect, clip, id);
    const bool clicked = itemClicked(rect, clip, id);
    drawFrame(*drawList, rect, hovered ? theme_.buttonHovered : theme_.buttonBackground,
            hovered ? theme_.inputBorderHover : theme_.buttonBorder, theme_.borderRadius, clip);
    decorateLog("[ ", " ]");
    drawText(*drawList, theme_.font, text,
            Vec2(rect.x + (rect.width - metrics.width) * 0.5f,
                    rect.y + (rect.height - metrics.height) * 0.5f),
            fontSize, theme_.buttonText, clip);
    return clicked;
}

static Color shade(const Color& color, float amount);

bool Context::textLink(StringView labelText, const Rect& bounds)
{
    if (!currentWindow()) return false;
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList || !(rect.width > 0.0f) || !(rect.height > 0.0f)) return false;
    const WidgetId id = combineIds(makeWidgetId(labelText), 0x544558544c494e4bull);
    const bool hovered = itemHovered(rect, clip, id);
    const bool clicked = itemClicked(rect, clip, id);
    if (hovered) pointerCursor_ = PointerCursor::Hand;
    if (!logOut_ && outOfView(rect, clip)) return clicked;
    const StringView text = visibleLabel(labelText);
    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    const Color color = hovered ? shade(theme_.linkColor, 1.25f) : theme_.linkColor;
    const float y = rect.y + (rect.height - metrics.height) * 0.5f;
    drawText(*drawList, theme_.font, text, Vec2(rect.x, y), scaledFontSize(), color, clip);
    drawList->addRectFilled(Rect(rect.x, y + metrics.height - 1.0f, metrics.width, 1.0f), color,
            intersect(rect, clip));
    return clicked;
}

bool Context::textLinkOpenUrl(StringView labelText, StringView url, const Rect& bounds)
{
    const bool clicked = textLink(labelText, bounds);
    if (clicked && openUrl_) openUrl_(url.size() > 0u ? url : visibleLabel(labelText));
    return clicked;
}

bool Context::textLink(StringView labelText)
{
    const TextMetrics metrics = measureText(theme_.font, visibleLabel(labelText), scaledFontSize());
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, metrics.width, metrics.height);
    const bool clicked = textLink(labelText,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height));
    advanceLayout(bounds);
    return clicked;
}

bool Context::textLinkOpenUrl(StringView labelText, StringView url)
{
    const bool clicked = textLink(labelText);
    if (clicked && openUrl_) openUrl_(url.size() > 0u ? url : visibleLabel(labelText));
    return clicked;
}

void Context::setOpenUrlHandler(ct::Function<void(StringView)> handler)
{
    openUrl_ = handler;
}

bool Context::checkbox(StringView labelText, bool& value, const Rect& bounds)
{
    const TextMetrics metrics = measureText(theme_.font, visibleLabel(labelText), scaledFontSize());
    return checkboxImpl(labelText, value, bounds, metrics);
}

bool Context::checkboxImpl(StringView labelText, bool& value, const Rect& bounds,
        const TextMetrics& metrics, const Rect& hitBounds)
{
    WindowState* window = currentWindow();
    if (!window) return false;

    const WidgetId id = makeWidgetId(labelText);
    const Rect widget = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList || widget.width <= 0.0f || widget.height <= 0.0f) return false;
    const StringView text = visibleLabel(labelText);
    // A caixa e o rótulo são um item só para o ponteiro, como no Checkbox do
    // ImGui: o rótulo à frente da caixa também carrega nela.
    const Rect hit = hitBounds.width > 0.0f ? contentRect(hitBounds) : widget;
    const bool hovered = itemHovered(hit, clip, id);
    const bool clicked = itemClicked(hit, clip, id);
    if (clicked) value = !value;
    if (!logOut_ && outOfView(widget, clip))
    {
        if (clicked) item_.edited = true;
        return clicked;
    }

    /* A square mark with the label beside it, the way the retained-mode CheckBox
       draws it: the box keeps the input colour and the tick is filled inside. */
    const float boxSize = widget.height < scaledFontSize() ? widget.height : scaledFontSize();
    const Rect box(widget.x + (widget.width - boxSize) * 0.5f,
            widget.y + (widget.height - boxSize) * 0.5f, boxSize, boxSize);
    drawFrame(*drawList, box, hovered ? theme_.buttonHovered : theme_.checkboxBackground,
            hovered ? theme_.inputBorderHover : theme_.inputBorder, theme_.borderRadius * 0.5f,
            clip);
    if (value)
    {
        const float margin = 3.0f;
        const float markSize = boxSize - margin * 2.0f;
        if (markSize > 0.0f)
            drawList->addRectFilled(Rect(box.x + margin, box.y + margin, markSize, markSize),
                    theme_.checkMark, clip);
    }

    const Vec2 textPosition(box.x + boxSize + theme_.windowPadding * 0.5f,
            widget.y + (widget.height - metrics.height) * 0.5f);
    decorateLog(value ? "[x] " : "[ ] ");
    drawText(*drawList, theme_.font, text, textPosition, scaledFontSize(), theme_.labelText, clip);
    if (clicked) item_.edited = true;
    return clicked;
}

bool Context::toggleSwitch(StringView labelText, bool& value, const Rect& bounds)
{
    const TextMetrics metrics = measureText(theme_.font, visibleLabel(labelText), scaledFontSize());
    return toggleSwitchImpl(labelText, value, bounds, metrics);
}

bool Context::toggleSwitchImpl(StringView labelText, bool& value, const Rect& bounds,
        const TextMetrics& metrics, const Rect& hitBounds)
{
    WindowState* window = currentWindow();
    if (!window) return false;

    const WidgetId id = makeWidgetId(labelText);
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList || rect.width <= 0.0f || rect.height <= 0.0f) return false;

    const StringView text = visibleLabel(labelText);
    // Como no checkbox: o rótulo à frente do interruptor também responde.
    const Rect hit = hitBounds.width > 0.0f ? contentRect(hitBounds) : rect;
    const bool hovered = itemHovered(hit, clip, id);
    const bool clicked = itemClicked(hit, clip, id);
    if (clicked) value = !value;

    const float trackHeight = rect.height * 0.62f;
    const float radius = trackHeight * 0.5f;
    const Rect track(rect.x, rect.y + (rect.height - trackHeight) * 0.5f, rect.width, trackHeight);
    const Color trackColor = value ? theme_.checkboxChecked
                                   : (hovered ? theme_.buttonHovered : theme_.checkboxBackground);
    if (track.width > radius * 2.0f)
        drawList->addRectFilled(
                Rect(track.x + radius, track.y, track.width - radius * 2.0f, track.height),
                trackColor, clip);
    drawList->addCircleFilled(Vec2(track.x + radius, track.y + radius), radius, trackColor, clip);
    drawList->addCircleFilled(Vec2(track.x + track.width - radius, track.y + radius), radius,
            trackColor, clip);

    const float handleX = value ? track.x + track.width - radius : track.x + radius;
    drawList->addCircleFilled(Vec2(handleX, track.y + radius), radius * 0.72f, theme_.switchThumb,
            clip);

    decorateLog(value ? "[x] " : "[ ] ");
    drawText(*drawList, theme_.font, text,
            Vec2(rect.x + rect.width + theme_.windowPadding * 0.5f,
                    rect.y + (rect.height - metrics.height) * 0.5f),
            scaledFontSize(), theme_.labelText, clip);
    if (clicked) item_.edited = true;
    return clicked;
}

bool Context::radioButton(StringView labelText, bool selected, const Rect& bounds)
{
    const TextMetrics metrics = measureText(theme_.font, visibleLabel(labelText), scaledFontSize());
    return radioButtonImpl(labelText, selected, bounds, metrics);
}

bool Context::radioButtonImpl(StringView labelText, bool selected, const Rect& bounds,
        const TextMetrics& metrics, const Rect& hitBounds)
{
    WindowState* window = currentWindow();
    if (!window) return false;

    const WidgetId id = makeWidgetId(labelText);
    const Rect box = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList) return false;
    const StringView text = visibleLabel(labelText);
    // Como no checkbox: o rótulo à frente do círculo também responde.
    const Rect hit = hitBounds.width > 0.0f ? contentRect(hitBounds) : box;
    const bool hovered = itemHovered(hit, clip, id);
    const bool clicked = itemClicked(hit, clip, id);
    const float radius = (box.width < box.height ? box.width : box.height) * 0.5f;
    const Vec2 center(box.x + box.width * 0.5f, box.y + box.height * 0.5f);
    const Color background = hovered ? theme_.buttonHovered : theme_.radioBackground;
    drawList->addCircleFilled(center, radius, background, clip);
    if (selected) drawList->addCircleFilled(center, radius * 0.52f, theme_.radioChecked, clip);

    const Vec2 textPosition(box.x + box.width + theme_.windowPadding * 0.5f,
            box.y + (box.height - metrics.height) * 0.5f);
    decorateLog(selected ? "(x) " : "( ) ");
    drawText(*drawList, theme_.font, text, textPosition, scaledFontSize(), theme_.labelText, clip);
    if (clicked) item_.edited = true;
    return clicked;
}

bool Context::selectable(StringView labelText, bool selected, const Rect& bounds)
{
    WindowState* window = currentWindow();
    if (!window) return false;

    const WidgetId id = makeWidgetId(labelText);
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList) return false;

    const StringView text = visibleLabel(labelText);
    // Covered: last frame the pointer was on something drawn over this row.
    const bool covered = selectableOverlap_ && hotLastFrame_ != InvalidWidgetId &&
                         hotLastFrame_ != id && activeWidget_ != id;
    const Rect reach = covered ? Rect() : clip;
    const bool hovered = itemHovered(rect, reach, id);
    const bool clicked = itemClicked(rect, reach, id);
    // Dentro de um bloco de escolha múltipla quem manda no realce é a seleção (que
    // o clique acabou de mudar): o destaque sai já com o valor novo.
    const bool highlighted = multiSelect_.active ? applyMultiSelectClick(id, selected, clicked) : selected;
    const Color background =
            highlighted ? theme_.selectableSelected
                        : (hovered ? theme_.selectableHovered : theme_.selectableBackground);
    drawList->addRectFilledRounded(rect, theme_.borderRadius, background, clip);

    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    Vec2 textPosition(rect.x + theme_.windowPadding * 0.5f,
            rect.y + (rect.height - metrics.height) * 0.5f);
    // A NaN fails both tests and a text too wide has nothing spare: both stay left.
    const float align = theme_.selectableTextAlign;
    const float spare = rect.width - theme_.windowPadding - metrics.width;
    if (align > 0.0f && spare > 0.0f) textPosition.x += spare * (align < 1.0f ? align : 1.0f);
    drawText(*drawList, theme_.font, text, textPosition, scaledFontSize(), theme_.labelText, clip);
    if (clicked)
    {
        // Como o Selectable do ImGui dentro de um popup: escolher o item fecha a
        // lista (o ImGuiItemFlags_AutoClosePopups).
        if (comboContentOpen_) openCombo_ = InvalidWidgetId;
        item_.edited = true;
    }
    return clicked;
}

bool Context::collapsingHeader(StringView labelText, bool& expanded, const Rect& bounds)
{
    return collapsingHeaderImpl(labelText, expanded, nullptr, bounds, TreeStyle());
}

bool Context::collapsingHeader(StringView labelText, bool& expanded, bool& open, const Rect& bounds)
{
    // Como o p_open do ImGui: com o header fechado não há nada para desenhar.
    if (!open) return false;
    return collapsingHeaderImpl(labelText, expanded, &open, bounds, TreeStyle());
}

bool Context::collapsingHeader(StringView labelText, bool& expanded, const TreeStyle& style,
        const Rect& bounds)
{
    return collapsingHeaderImpl(labelText, expanded, nullptr, bounds, style);
}

bool Context::collapsingHeaderImpl(StringView labelText, bool& expanded, bool* open,
        const Rect& bounds, const TreeStyle& style)
{
    WindowState* window = currentWindow();
    if (!window) return false;

    const WidgetId id = makeWidgetId(labelText);
    Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList) return false;
    // Uma linha que enche a largura (SpanAvailWidth) leva o rato em toda ela.
    if (style.spanAvailWidth) rect.width = availableWidth();
    const float labelX = rect.x;
    if (style.spanFullWidth) spanTreeRow(rect);

    const StringView text = visibleLabel(labelText);
    // O botão de fecho tem id próprio: fechar não pode ser o mesmo clique que
    // abre e fecha a secção.
    const float buttonSize = rect.height - theme_.padding;
    const Rect closeRect(rect.x + rect.width - buttonSize - theme_.padding * 0.5f,
            rect.y + (rect.height - buttonSize) * 0.5f, buttonSize, buttonSize);
    const WidgetId closeId = combineIds(id, 0x434c4f5345484452ull);
    const bool closeHovered = open && itemHovered(closeRect, clip, closeId);
    const bool closeClicked = open && itemClicked(closeRect, clip, closeId, false);
    if (closeClicked)
    {
        *open = false;
        return false;
    }

    const float arrowSize = rect.height * 0.22f;
    const float arrowX = labelX + theme_.windowPadding;
    const float arrowY = rect.y + rect.height * 0.5f;
    // Só a seta abre e fecha quando o estilo o pede: a carregada na seta é um item
    // próprio, e o resto da linha é outro.
    const Rect arrowRect(arrowX - arrowSize * 0.5f, rect.y, arrowSize * 2.0f, rect.height);
    const WidgetId arrowId = combineIds(id, 0x545245454152524full);
    // Com o openOnArrow a seta é um item próprio: só ela abre e fecha, e o clique
    // no rótulo fica a ser o clique da linha (é o que um treeItem já faz).
    const bool arrowClicked = style.openOnArrow && itemClicked(arrowRect, clip, arrowId, false);
    const bool hovered = itemHovered(rect, clip, id);
    const bool rowClicked = itemClicked(rect, clip, id);
    if (arrowClicked) item_.clicked = true;
    const bool toggled = arrowClicked || (rowClicked && !style.openOnArrow);
    if (toggled)
    {
        expanded = !expanded;
        item_.edited = true;
        item_.toggledOpen = true;
    }

    if (!logOut_ && outOfView(rect, clip)) return expanded;

    const Color background =
            style.selected ? theme_.selectableSelected
                           : (hovered ? theme_.buttonHovered : theme_.collapsibleHeaderBg);
    drawList->addRectFilledRounded(rect, theme_.borderRadius, background, clip);
    if (style.bullet)
    {
        drawList->addCircleFilled(Vec2(arrowX + arrowSize * 0.5f, arrowY), arrowSize * 0.4f,
                theme_.menuSubmenuArrow, clip);
    }
    else
    {
        const Vec2 arrow[] = { expanded ? Vec2(arrowX, arrowY - arrowSize * 0.5f)
                                        : Vec2(arrowX - arrowSize * 0.25f, arrowY - arrowSize),
            expanded ? Vec2(arrowX + arrowSize, arrowY - arrowSize * 0.5f)
                     : Vec2(arrowX - arrowSize * 0.25f, arrowY + arrowSize),
            expanded ? Vec2(arrowX + arrowSize * 0.5f, arrowY + arrowSize * 0.5f)
                     : Vec2(arrowX + arrowSize * 0.75f, arrowY) };
        drawList->addPolygonFilled(Span<const Vec2>(arrow), theme_.menuSubmenuArrow, clip);
    }

    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    // Com botão de fecho, o título tem de parar antes dele.
    const Rect titleClip =
            open ? intersect(clip,
                           Rect(rect.x, rect.y, closeRect.x > rect.x ? closeRect.x - rect.x : 0.0f,
                                   rect.height))
                 : clip;
    decorateLog("### ", " ###");
    drawText(*drawList, theme_.font, text,
            Vec2(arrowX + arrowSize + theme_.windowPadding,
                    rect.y + (rect.height - metrics.height) * 0.5f),
            scaledFontSize(), theme_.labelText, titleClip);

    if (open)
    {
        if (closeHovered)
            drawList->addRectFilledRounded(closeRect, theme_.borderRadius, theme_.buttonHovered,
                    clip);
        const float cx = closeRect.x + closeRect.width * 0.5f;
        const float cy = closeRect.y + closeRect.height * 0.5f;
        const float radius = closeRect.height * 0.2f;
        const Color color = closeHovered ? theme_.buttonText : theme_.textDisabled;
        drawList->addLine(Vec2(cx - radius, cy - radius), Vec2(cx + radius, cy + radius), color,
                clip);
        drawList->addLine(Vec2(cx + radius, cy - radius), Vec2(cx - radius, cy + radius), color,
                clip);
    }
    return expanded || logOpensNode();
}

bool Context::treeNode(StringView labelText, bool& expanded, const Rect& bounds)
{
    return treeNode(labelText, expanded, TreeStyle(), bounds);
}

bool Context::treeNode(StringView labelText, bool& expanded, const TreeStyle& style,
        const Rect& bounds)
{
    WindowState* window = currentWindow();
    if (!window) return false;

    const WidgetId id = makeWidgetId(labelText);
    Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList) return false;
    if (style.spanAvailWidth) rect.width = availableWidth();
    const float labelX = rect.x;
    if (style.spanFullWidth) spanTreeRow(rect);

    const float arrowSize = rect.height * 0.20f;
    const float arrowX = labelX + theme_.windowPadding * 0.75f;
    const float arrowY = rect.y + rect.height * 0.5f;
    const Rect arrowRect(arrowX - arrowSize * 0.5f, rect.y, arrowSize * 2.0f, rect.height);
    const WidgetId arrowId = combineIds(id, 0x545245454152524full);
    const bool arrowClicked = style.openOnArrow && itemClicked(arrowRect, clip, arrowId, false);
    const bool hovered = itemHovered(rect, clip, id);
    const bool rowClicked = itemClicked(rect, clip, id);
    if (arrowClicked) item_.clicked = true;
    const bool toggled = arrowClicked || (rowClicked && !style.openOnArrow);
    if (toggled)
    {
        expanded = !expanded;
        item_.edited = true;
        item_.toggledOpen = true;
    }
    if (navEnabled_) treeRowKeys(id, arrowId, labelX, expanded, style);

    if (!logOut_ && outOfView(rect, clip)) return expanded;
    if (style.selected)
        drawList->addRectFilledRounded(rect, theme_.borderRadius, theme_.selectableSelected, clip);
    else if (style.framed)
        drawList->addRectFilledRounded(rect, theme_.borderRadius,
                hovered ? theme_.buttonHovered : theme_.collapsibleHeaderBg, clip);
    else if (hovered)
        drawList->addRectFilled(rect, theme_.buttonHovered, clip);

    const StringView text = visibleLabel(labelText);
    if (style.bullet)
    {
        // Um nó de bullet não tem seta: a marca é o ponto, aberto ou fechado (é o
        // ImGuiTreeNodeFlags_Bullet do demo), e a linha abre e fecha na mesma.
        drawList->addCircleFilled(Vec2(arrowX + arrowSize * 0.5f, arrowY), arrowSize * 0.4f,
                theme_.menuSubmenuArrow, clip);
    }
    else
    {
        const Vec2 arrow[] = { expanded ? Vec2(arrowX, arrowY - arrowSize * 0.5f)
                                        : Vec2(arrowX - arrowSize * 0.25f, arrowY - arrowSize),
            expanded ? Vec2(arrowX + arrowSize, arrowY - arrowSize * 0.5f)
                     : Vec2(arrowX - arrowSize * 0.25f, arrowY + arrowSize),
            expanded ? Vec2(arrowX + arrowSize * 0.5f, arrowY + arrowSize * 0.5f)
                     : Vec2(arrowX + arrowSize * 0.75f, arrowY) };
        drawList->addPolygonFilled(Span<const Vec2>(arrow), theme_.menuSubmenuArrow, clip);
    }

    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    decorateLog("> ");
    drawText(*drawList, theme_.font, text,
            Vec2(arrowX + arrowSize + theme_.windowPadding * 0.75f,
                    rect.y + (rect.height - metrics.height) * 0.5f),
            scaledFontSize(), theme_.labelText, clip);
    return expanded || logOpensNode();
}

void Context::spanTreeRow(Rect& rect)
{
    const float right = larger(layout_.origin.x + availableWidth(), rect.right());
    if (layout_.baseOriginX < rect.x) rect.x = layout_.baseOriginX;
    rect.width = right - rect.x;
}

void Context::treeRowKeys(WidgetId id, WidgetId arrowId, float x, bool& expanded,
        const TreeStyle& style)
{
    if (disabledDepth_ > 0u || tooltipOpen_ || !navigationHere()) return;
    const WidgetId child = childStack_.empty() ? InvalidWidgetId : childStack_.back().id;
    const auto sameArea = [&](const TreeRow& row)
    { return row.window == currentWindow_ && row.child == child; };
    while (!treeRows_.empty() && sameArea(treeRows_.back()) && treeRows_.back().x >= x - 0.5f)
        treeRows_.pop_back();
    WidgetId parent = InvalidWidgetId;
    for (auto i = treeRows_.size(); i > 0u; --i)
        if (sameArea(treeRows_[i - 1u]) && treeRows_[i - 1u].x < x - 0.5f)
        {
            parent = treeRows_[i - 1u].id;
            break;
        }
    TreeRow row;
    row.id = id;
    row.window = currentWindow_;
    row.child = child;
    row.x = x;
    treeRows_.push_back(row);

    if (!style.navLeftJumpsToParent || navKeysUsed_ || menuWasOpenAtFrameStart_ ||
            activeWidget_ != InvalidWidgetId || leftPressed_ == rightPressed_)
        return;
    if (!hasKeyboardFocus(id) && !(style.openOnArrow && hasKeyboardFocus(arrowId))) return;
    if (leftPressed_ ? expanded : !expanded)
    {
        expanded = !expanded;
        item_.edited = true;
        item_.toggledOpen = true;
        navKeysUsed_ = true;
        navVisible_ = true;
    }
    else if (leftPressed_ && parent != InvalidWidgetId)
    {
        focusedWidget_ = parent;
        textInputWidget_ = InvalidWidgetId;
        navKeysUsed_ = true;
        navVisible_ = true;
        for (const NavItem& item: navItems_)
            if (item.id == parent)
            {
                navScrollTo(item);
                break;
            }
    }
}

bool Context::treeItem(StringView labelText, bool& expanded, const TreeItemStyle& style,
        const Rect& bounds)
{
    return treeItem(makeWidgetId(labelText), labelText, expanded, style, bounds, nullptr);
}

bool Context::treeItem(WidgetId nodeId, StringView labelText, bool& expanded,
        const TreeItemStyle& style, const Rect& bounds, TreeDrop* drop)
{
    WindowState* window = currentWindow();
    if (!window || nodeId == InvalidWidgetId) return false;

    const WidgetId id = combineIds(makeWidgetId(labelText), nodeId);
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList || rect.width <= 0.0f || rect.height <= 0.0f) return false;

    const StringView text = visibleLabel(labelText);
    const float arrowWidth = rect.height * 0.65f;
    const Rect arrowRect(rect.x, rect.y, arrowWidth, rect.height);
    const WidgetId arrowId = combineIds(id, 0x4152524f57ull);
    const uint32_t left = buttonIndex(PointerButton::Left);
    const Rect visible = intersect(rect, clip);
    const bool pressedOnRow = drop != nullptr && !style.disabled &&
                              pointerPressedIn(visible, left) && activeWidget_ == InvalidWidgetId &&
                              !contains(arrowRect, pointer_.pressedPosition[left]);
    if (pressedOnRow)
    {
        // Keep the regular row click available for selection. The item becomes a
        // drag source only if it moves far enough on a subsequent frame.
        dragDrop_.widget = id;
        dragDrop_.payload.type = 0x545245454954454dull;
        dragDrop_.payload.source = nodeId;
        dragDrop_.payload.data = nodeId;
        dragDrop_.preview = String(labelText.data(), labelText.size());
        dragDrop_.flags = DragDropFlags::None;
        dragDrop_.pressedPosition = pointer_.pressedPosition[left];
        dragDrop_.armed = true;
        dragDrop_.active = false;
        dragDrop_.accepted = false;
    }
    if (dragDrop_.armed && dragDrop_.widget == id && activeWidget_ == id)
    {
        const float deltaX = pointer_.position.x - dragDrop_.pressedPosition.x;
        const float deltaY = pointer_.position.y - dragDrop_.pressedPosition.y;
        if (pointer_.down[left] && deltaX * deltaX + deltaY * deltaY >= dragThreshold_ * dragThreshold_)
            dragDrop_.active = true;
    }
    const bool rowHovered = !style.disabled && itemHovered(rect, clip, id);
    const bool arrowHovered =
            !style.disabled && !style.leaf && itemHovered(arrowRect, clip, arrowId);
    const bool expansionClicked =
            !style.disabled && !style.leaf && itemClicked(arrowRect, clip, arrowId);
    if (expansionClicked)
    {
        expanded = !expanded;
        item_.toggledOpen = true;
    }
    const bool selected = !style.disabled && !expansionClicked && itemClicked(rect, clip, id);
    if (expansionClicked || selected) item_.edited = true;

    const Color rowColor = style.selected
                                   ? theme_.selectableSelected
                                   : (rowHovered ? theme_.selectableHovered : theme_.inputBg);
    if (style.selected || rowHovered) drawList->addRectFilled(rect, rowColor, clip);

    const float centerY = rect.y + rect.height * 0.5f;
    const float iconSize = rect.height * 0.38f;
    const float iconX = rect.x + arrowWidth + theme_.windowPadding * 0.25f;
    if (!style.leaf)
    {
        const float arrowSize = rect.height * 0.20f;
        const float arrowX = rect.x + arrowWidth * 0.35f;
        const Vec2 arrow[] = { expanded ? Vec2(arrowX, centerY - arrowSize * 0.5f)
                                        : Vec2(arrowX - arrowSize * 0.25f, centerY - arrowSize),
            expanded ? Vec2(arrowX + arrowSize, centerY - arrowSize * 0.5f)
                     : Vec2(arrowX - arrowSize * 0.25f, centerY + arrowSize),
            expanded ? Vec2(arrowX + arrowSize * 0.5f, centerY + arrowSize * 0.5f)
                     : Vec2(arrowX + arrowSize * 0.75f, centerY) };
        drawList->addPolygonFilled(Span<const Vec2>(arrow), theme_.menuSubmenuArrow, clip);
    }
    const Color iconColor =
            style.disabled ? Color(style.typeColor.r, style.typeColor.g, style.typeColor.b, 90u)
                           : style.typeColor;
    drawList->addRectFilled(Rect(iconX, centerY - iconSize * 0.5f, iconSize, iconSize), iconColor,
            clip);

    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    const Color textColor =
            style.disabled ? Color(theme_.labelText.r, theme_.labelText.g, theme_.labelText.b, 110u)
                           : theme_.labelText;
    drawText(*drawList, theme_.font, text,
            Vec2(iconX + iconSize + theme_.windowPadding * 0.5f,
                    rect.y + (rect.height - metrics.height) * 0.5f),
            scaledFontSize(), textColor, clip);
    if (drop && dragDrop_.active && dragDrop_.payload.type == 0x545245454954454dull &&
            dragDrop_.payload.source != nodeId && !style.disabled && pointerOver(visible))
    {
        const float localY = pointer_.position.y - rect.y;
        const TreeDropPosition position =
                localY < rect.height * 0.25f ? TreeDropPosition::Before
                : (localY >= rect.height * 0.75f || (style.leaf && !style.acceptsChildren))
                        ? TreeDropPosition::After
                        : TreeDropPosition::Inside;
        if (position == TreeDropPosition::Inside)
            drawList->addRect(rect, theme_.dialogBtnPrimary, clip, 2.0f);
        else
        {
            const float lineY =
                    position == TreeDropPosition::Before ? rect.y : rect.y + rect.height;
            drawList->addLine(Vec2(rect.x, lineY), Vec2(rect.x + rect.width, lineY),
                    theme_.dialogBtnPrimary, clip, 2.0f);
        }
        if (pointer_.released[left])
        {
            drop->source = dragDrop_.payload.source;
            drop->target = nodeId;
            drop->position = position;
            dragDrop_.accepted = true;
        }
    }
    (void) arrowHovered;
    return selected;
}

// ── Tabs a sério (beginTabBar/beginTabItem) ──────────────────────────────────
static bool tabListContains(const ct::Vector<ig::WidgetId>& list, ig::WidgetId id)
{
    for (ct::Vector<ig::WidgetId>::size_type i = 0u; i < list.size(); ++i)
    {
        if (list[i] == id) return true;
    }
    return false;
}

static int tabListIndex(const ct::Vector<ig::WidgetId>& list, ig::WidgetId id)
{
    for (ct::Vector<ig::WidgetId>::size_type i = 0u; i < list.size(); ++i)
    {
        if (list[i] == id) return static_cast<int>(i);
    }
    return -1;
}

static void tabListMoveTo(ct::Vector<ig::WidgetId>& list, ig::WidgetId id, int index)
{
    const int from = tabListIndex(list, id);
    if (from < 0 || index < 0 || from == index) return;
    list.erase(list.begin() + from);
    if (index > static_cast<int>(list.size())) index = static_cast<int>(list.size());
    list.insert(list.begin() + index, id);
}

bool Context::beginTabBar(StringView idText, unsigned flags)
{
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    if (!window || !drawList || idText.empty() || tabBarDepth_ >= kTabBarStackSize) return false;
    const float width = calcItemWidth();
    if (width <= 0.0f) return false;
    const Rect row(layout_.cursor.x, layout_.cursor.y, width, scaledWidgetHeight());
    // A faixa das tabs é a barra toda menos o botão da lista (ver o
    // TabListPopupButton), que fica encostado à esquerda.
    const float listButtonWidth = (flags & TabBarFlags::TabListPopupButton) != 0u
                                          ? scaledFontSize() + theme_.itemSpacing
                                          : 0.0f;
    const WidgetId parentId = idStack_.empty() ? InvalidWidgetId : idStack_.back();
    const WidgetId id = combineIds(parentId, combineIds(makeWidgetId(idText), 0x544142424152ull));
    TabBarState* state = tabBars_.find(id);
    if (!state)
    {
        tabBars_.put(id, TabBarState());
        state = tabBars_.find(id);
        if (!state) return false;
    }
    state->frame = frameNumber_;
    state->seenThisFrame.clear();
    // Quem abre o conteúdo neste frame é quem estava escolhido no início dele: uma
    // tab escolhida agora mesmo realça já, mas o conteúdo dela é do frame seguinte.
    state->frameSelected = state->selected;
    TabBarSubmitState& submit = tabBarStack_[tabBarDepth_++];
    submit.id = id;
    submit.parentLayout = layout_;
    submit.row = row;
    submit.flags = flags;
    submit.cursorX = row.x + listButtonWidth;
    submit.contentHeight = 0.0f;
    submit.tabsX = row.x + listButtonWidth;
    submit.tabsWidth = row.width - listButtonWidth;
    submit.leadingTabWidth = 0.0f;
    submit.leadingButtonWidth = 0.0f;
    submit.trailingTabWidth = 0.0f;
    submit.trailingButtonWidth = 0.0f;
    submit.buttonsWidth = 0.0f;
    // A faixa da barra: uma linha por trás das tabs.
    drawList->addRectFilled(row, theme_.panelColor, contentClip());
    idStack_.push_back(id);
    if (idTool_) idToolName(idText);
    if (listButtonWidth > 0.0f) tabListPopupButton(listButtonWidth, *state);
    if (scopes_) openScope(ScopeTabBar, idText);
    return true;
}

// O botão da lista de tabs (o TabListPopupButton): o combo sem pré-visualização
// que o ImGui encosta à esquerda da barra. A lista é a do frame anterior (as tabs
// deste frame ainda não foram submetidas, e no ImGui é igual); escolher uma vale
// já para o realce, como um clique nela.
void Context::tabListPopupButton(float width, TabBarState& state)
{
    DrawList* drawList = currentDrawList();
    if (!drawList) return;
    const bool open = beginCombo("##list", StringView(), width, 12);
    if (!open) return;
    for (ct::Vector<WidgetId>::size_type i = 0u; i < state.order.size(); ++i)
    {
        const String* name = state.names.find(state.order[i]);
        if (!name) continue;
        if (selectable(*name, state.selected == state.order[i], 0.0f))
            state.selected = state.order[i];
    }
    endCombo();
}

// The tabs between the two ends when they are wider than what is left for them: the wheel, the arrows and the
// strip the next frame shows them in.
void Context::scrollTabBar(TabBarState& state, const TabBarSubmitState& submit, float total)
{
    const float x = submit.tabsX + submit.leadingButtonWidth + submit.leadingTabWidth;
    float width = submit.tabsX + submit.tabsWidth - submit.trailingButtonWidth - submit.trailingTabWidth - x;
    if (width < 0.0f) width = 0.0f;
    state.stripX = x;
    if (total <= width + 0.5f || (submit.flags & TabBarFlags::Fitting) != 0u)
    {
        state.stripWidth = width;
        state.maximumScroll = 0.0f;
        state.scrollX = 0.0f;
        state.shownTab = state.selected;
        return;
    }
    const float arrow = scaledFontSize() + theme_.itemSpacing;
    width = width > arrow * 2.0f ? width - arrow * 2.0f : 0.0f;
    const float maximum = total - width;
    state.stripWidth = width;
    state.maximumScroll = maximum;

    const Rect clip = contentClip();
    if (pointerOver(intersect(submit.row, clip)))
    {
        const float wheel = pointer_.wheelX != 0.0f ? pointer_.wheelX : pointer_.wheelY;
        if (wheel != 0.0f)
        {
            state.scrollX -= wheel * scaledWidgetHeight() * 2.0f;
            if (pointer_.wheelX != 0.0f) pointer_.wheelX = 0.0f;
            else
                pointer_.wheelY = 0.0f;
        }
    }

    DrawList* drawList = currentDrawList();
    for (int side = 0; side < 2 && drawList; ++side)
    {
        const Rect rect(x + width + arrow * static_cast<float>(side), submit.row.y, arrow, submit.row.height);
        const Rect visible = intersect(rect, clip);
        const WidgetId id = combineIds(submit.id, 0x5441424152524f57ull + static_cast<uint64_t>(side));
        const bool enabled = side == 0 ? state.scrollX > 0.0f : state.scrollX < maximum;
        const bool hovered = itemHovered(rect, visible, id);
        if (itemClicked(rect, visible, id, false) && enabled)
            state.scrollX += (side == 0 ? -0.5f : 0.5f) * (width > arrow ? width : arrow);
        drawList->addRectFilled(rect, hovered && enabled ? theme_.buttonHovered : theme_.panelColor, clip);
        const float r = scaledFontSize() * 0.28f;
        const float point = side == 0 ? -r : r;
        const Vec2 c(rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f);
        const Color color = enabled ? theme_.menuSubmenuArrow : theme_.textDisabled;
        drawList->addLine(Vec2(c.x - point * 0.5f, c.y - r), Vec2(c.x + point * 0.5f, c.y), color, clip, 1.5f);
        drawList->addLine(Vec2(c.x + point * 0.5f, c.y), Vec2(c.x - point * 0.5f, c.y + r), color, clip, 1.5f);
    }

    // a tab just selected, or reached with the keys, comes into view
    WidgetId show = InvalidWidgetId;
    if (state.shownFocus != focusedWidget_) show = focusedWidget_;
    if (state.shownTab != state.selected) show = state.selected;
    state.shownFocus = focusedWidget_;
    state.shownTab = state.selected;
    float at = 0.0f;
    for (ct::Vector<WidgetId>::size_type i = 0u; i < state.order.size() && show != InvalidWidgetId; ++i)
    {
        const unsigned* band = state.bands.find(state.order[i]);
        if (band && *band != TabItemFlags::None) continue;
        const float* tab = state.widths.find(state.order[i]);
        const float tabWidth = tab ? *tab : 0.0f;
        if (state.order[i] == show)
        {
            if (at + tabWidth > state.scrollX + width) state.scrollX = at + tabWidth - width;
            if (at < state.scrollX) state.scrollX = at;
            break;
        }
        at += tabWidth;
    }
    state.scrollX = clamp(state.scrollX, 0.0f, maximum);
}

// A posição de uma tab na faixa (a do frame seguinte): onde o cursor da banda está,
// mais a largura dela.
float Context::tabPlacePosition(TabBarState& state, WidgetId tab, float x)
{
    const float* width = state.widths.find(tab);
    state.positions.put(tab, x);
    return x + (width ? *width : 0.0f);
}

void Context::endTabBar()
{
    if (scopes_ && !closeScope(ScopeTabBar)) return;
    if (tabBarDepth_ <= 0) return;
    const TabBarSubmitState submit = tabBarStack_[--tabBarDepth_];
    if (!idStack_.empty()) idStack_.pop_back();
    if (TabBarState* state = tabBars_.find(submit.id))
    {
        // A ordem e as posições para o frame seguinte: as tabs que já não são
        // submetidas saem, as novas entram no fim, e cada uma fica onde a soma das
        // larguras a põe (uma largura que ainda não se conhece vale 0).
        for (ct::Vector<WidgetId>::size_type i = 0u; i < state->order.size();)
        {
            if (tabListContains(state->seenThisFrame, state->order[i]))
            {
                ++i;
                continue;
            }
            // A tab que já não é submetida sai da ordem e leva a banda e o nome
            // com ela.
            state->bands.erase(state->order[i]);
            state->names.erase(state->order[i]);
            state->order.erase(state->order.begin() + static_cast<long>(i));
        }
        for (ct::Vector<WidgetId>::size_type i = 0u; i < state->seenThisFrame.size(); ++i)
        {
            if (!tabListContains(state->order, state->seenThisFrame[i]))
                state->order.push_back(state->seenThisFrame[i]);
        }
        // A tab escolhida que deixou de ser submetida (o documento fechou-se) dá o
        // lugar à primeira: um clique no x dela não pode deixar a barra vazia.
        if (!tabListContains(state->seenThisFrame, state->selected))
        {
            state->selected = InvalidWidgetId;
            for (ct::Vector<WidgetId>::size_type i = 0u;
                    i < state->seenThisFrame.size() && state->selected == InvalidWidgetId; ++i)
                if (state->names.find(state->seenThisFrame[i])) state->selected = state->seenThisFrame[i];
        }
        state->lastCount = 0;
        for (ct::Vector<WidgetId>::size_type i = 0u; i < state->seenThisFrame.size(); ++i)
            if (state->names.find(state->seenThisFrame[i])) ++state->lastCount;
        state->buttonsWidth = submit.buttonsWidth;
        // O arrasto acaba no fim da barra: todas as tabs já foram submetidas, por isso
        // a troca de ordem já teve a sua chance.
        if (pointer_.released[buttonIndex(PointerButton::Left)])
        {
            if (activeWidget_ == combineIds(state->dragTab, 0x54414244524147ull))
                activeWidget_ = InvalidWidgetId;
            state->dragTab = InvalidWidgetId;
        }
        // As posições do frame seguinte saem da ordem: as Leading encostadas à
        // esquerda, as do meio a seguir a elas, e as Trailing encostadas à direita
        // (ao contrário, para a primeira delas ficar mais à esquerda).
        float x = submit.tabsX + submit.leadingButtonWidth;
        for (ct::Vector<WidgetId>::size_type i = 0u; i < state->order.size(); ++i)
        {
            const unsigned* band = state->bands.find(state->order[i]);
            if (band && *band == TabItemFlags::Leading)
                x = tabPlacePosition(*state, state->order[i], x);
        }
        float total = 0.0f;
        for (ct::Vector<WidgetId>::size_type i = 0u; i < state->order.size(); ++i)
        {
            const unsigned* band = state->bands.find(state->order[i]);
            if (band && *band != TabItemFlags::None) continue;
            const float* width = state->widths.find(state->order[i]);
            total += width ? *width : 0.0f;
        }
        scrollTabBar(*state, submit, total);
        x -= state->scrollX;
        for (ct::Vector<WidgetId>::size_type i = 0u; i < state->order.size(); ++i)
        {
            const unsigned* band = state->bands.find(state->order[i]);
            if (band && *band != TabItemFlags::None) continue;
            x = tabPlacePosition(*state, state->order[i], x);
        }
        float right = submit.tabsX + submit.tabsWidth - submit.trailingButtonWidth;
        for (ct::Vector<WidgetId>::size_type i = state->order.size(); i > 0u; --i)
        {
            const WidgetId tab = state->order[i - 1u];
            const unsigned* band = state->bands.find(tab);
            if (!band || *band != TabItemFlags::Trailing) continue;
            const float* width = state->widths.find(tab);
            right -= width ? *width : 0.0f;
            state->positions.put(tab, right);
        }
    }
    // A barra fecha por baixo, com o conteúdo da tab escolhida dentro dela.
    const Rect bounds(submit.row.x, submit.row.y, submit.row.width,
            submit.row.height + submit.contentHeight);
    DrawList* drawList = currentDrawList();
    if (drawList && submit.contentHeight > 0.0f)
    {
        drawList->addLine(Vec2(bounds.x, bounds.y + bounds.height),
                Vec2(bounds.x + bounds.width, bounds.y + bounds.height), theme_.borderColor,
                contentClip(), 1.0f);
    }
    layout_ = submit.parentLayout;
    advanceLayout(bounds);
}

// Where a tab may show: the tabs between the ends are cut by the strip when they scroll.
Rect Context::tabStripClip(const TabBarState& state, const TabBarSubmitState& submit, unsigned band) const
{
    const Rect clip = contentClip();
    if (band != TabItemFlags::None || state.maximumScroll <= 0.0f) return clip;
    return intersect(Rect(state.stripX, submit.row.y, state.stripWidth, submit.row.height), clip);
}

bool Context::beginTabItem(StringView labelText, bool* open, unsigned flags)
{
    if (tabBarDepth_ <= 0 || tabItemOpenInCurrentBar()) return false;
    TabBarSubmitState& submit = tabBarStack_[tabBarDepth_ - 1];
    TabBarState* state = tabBars_.find(submit.id);
    DrawList* drawList = currentDrawList();
    if (!state || !drawList) return false;
    const Rect clip = contentClip();
    const WidgetId tabId = combineIds(submit.id, makeWidgetId(labelText));
    const bool isNew = !tabListContains(state->order, tabId);
    if (!tabListContains(state->seenThisFrame, tabId)) state->seenThisFrame.push_back(tabId);
    // A primeira tab de uma barra nova fica escolhida, e com o AutoSelectNewTabs
    // qualquer tab que apareça pela primeira vez também (é o que faz um documento
    // novo abrir à frente).
    if (state->selected == InvalidWidgetId ||
            (isNew && (submit.flags & TabBarFlags::AutoSelectNewTabs) != 0u))
        state->selected = tabId;
    if ((flags & TabItemFlags::SetSelected) != 0u) state->selected = tabId;
    // Uma barra nova (sem nada escolhido no início do frame) abre já a primeira tab:
    // sem isto o primeiro frame de uma barra saía vazio.
    if (state->frameSelected == InvalidWidgetId && state->selected == tabId)
        state->frameSelected = tabId;

    const StringView text = visibleLabel(labelText);
    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    const float padding = theme_.windowPadding;
    // A banda da tab (Leading/Trailing): as das pontas não se misturam com as do
    // meio, nem na largura que o Fitting divide.
    const unsigned band = flags & (TabItemFlags::Leading | TabItemFlags::Trailing);
    state->bands.put(tabId, band);
    state->names.put(tabId, String(labelText.data(), labelText.size()));
    float tabWidth = metrics.width + padding * 2.0f + (open ? metrics.height : 0.0f);
    if ((submit.flags & TabBarFlags::Fitting) != 0u)
    {
        // As tabs dividem a faixa que sobra: é o que faz caberem todas na largura.
        // Quantas são só se sabe no fim do frame, por isso a divisão é pela conta do
        // frame anterior (na primeira é pela que já se viu).
        const int count = state->lastCount > static_cast<int>(state->seenThisFrame.size())
                                  ? state->lastCount
                                  : static_cast<int>(state->seenThisFrame.size());
        const float available = submit.tabsWidth - submit.leadingTabWidth -
                                submit.leadingButtonWidth - submit.trailingTabWidth -
                                submit.trailingButtonWidth - state->buttonsWidth;
        if (count > 0 && available > 0.0f)
        {
            const float share = available / static_cast<float>(count);
            if (share < tabWidth) tabWidth = share;
        }
    }
    // A tab nasce onde a ordem a pôs no frame anterior; uma tab nova nasce a seguir
    // à última submetida - ou na ponta que a banda dela pedir.
    float tabX = submit.cursorX;
    const float* position = state->positions.find(tabId);
    if (position) tabX = *position;
    if (band == TabItemFlags::Leading)
    {
        // As tabs Leading encostam-se à direita dos botões Leading (o "?" fica antes
        // delas).
        if (!position) tabX = submit.tabsX + submit.leadingButtonWidth + submit.leadingTabWidth;
        submit.leadingTabWidth += tabWidth;
    }
    else if (band == TabItemFlags::Trailing)
    {
        // As do lado direito encostam-se à esquerda dos botões Trailing (o "+" fica
        // depois delas, na ponta).
        submit.trailingTabWidth += tabWidth;
        if (!position)
            tabX = submit.tabsX + submit.tabsWidth - submit.trailingButtonWidth -
                   submit.trailingTabWidth;
    }
    else if (!position)
    {
        // Uma tab do meio nunca entra na banda das pontas: o que as pontas ocuparem
        // neste frame (um botão Leading submetido antes desta, por exemplo) empurra-a.
        const float afterLeading =
                submit.tabsX + submit.leadingButtonWidth + submit.leadingTabWidth;
        if (submit.cursorX < afterLeading) submit.cursorX = afterLeading;
        tabX = submit.cursorX;
        submit.cursorX += tabWidth;
    }
    state->widths.put(tabId, tabWidth);
    const Rect tabRect(tabX, submit.row.y, tabWidth, submit.row.height);
    const Rect barClip = tabStripClip(*state, submit, band);
    const Rect tabClip = intersect(tabRect, barClip);

    const uint32_t left = buttonIndex(PointerButton::Left);
    const uint32_t middle = buttonIndex(PointerButton::Middle);
    const Rect closeRect(tabRect.x + tabRect.width - padding - metrics.height * 0.5f,
            tabRect.y + (tabRect.height - metrics.height) * 0.5f, metrics.height, metrics.height);
    const WidgetId closeId = combineIds(tabId, 0x544142434c4f5345ull);
    bool closed = false;
    bool closeHovered = false;
    if (open)
    {
        closeHovered = itemHovered(closeRect, tabClip, closeId);
        if (itemClicked(closeRect, tabClip, closeId, false))
        {
            *open = false;
            closed = true;
        }
    }
    // O botão do meio fecha a tab (é o que o NoCloseWithMiddleMouseButton desliga).
    if (open && !closed && (submit.flags & TabBarFlags::NoCloseWithMiddleMouseButton) == 0u &&
            pointerPressedIn(tabClip, middle) && activeWidget_ == InvalidWidgetId)
    {
        *open = false;
        closed = true;
    }
    bool hovered = false;
    bool clicked = false;
    if (!closed)
    {
        hovered = itemHovered(tabRect, tabClip, tabId);
        clicked = itemClicked(tabRect, tabClip, tabId);
    }
    if (closed) hovered = itemHovered(tabRect, tabClip, tabId);
    if (clicked) state->selected = tabId;

    // Arrastar uma tab para cima de outra troca-lhes a ordem (Reorderable). A
    // troca vale para o frame seguinte, que é quando as posições são recalculadas.
    if ((submit.flags & TabBarFlags::Reorderable) != 0u)
    {
        const WidgetId dragId = combineIds(tabId, 0x54414244524147ull);
        // O arrasto começa pendente (o clique já pôs esta tab ativa) e só agarra a tab
        // quando o ponteiro anda: assim um clique simples continua a escolhê-la.
        // A carregada no x não agarra a tab (o x é o item que fecha): só conta quando
        // a tab tem mesmo o botão de fechar.
        const bool pressedOnClose = open && contains(closeRect, pointer_.pressedPosition[left]);
        if (!closed && pointerPressedIn(tabClip, left) && activeWidget_ == tabId && !pressedOnClose)
        {
            state->dragTab = tabId;
            state->dragStartX = pointer_.position.x;
        }
        if (state->dragTab == tabId && activeWidget_ == tabId && pointer_.down[left] &&
                fabsf(pointer_.position.x - state->dragStartX) > dragThreshold_ * 1.5f)
        {
            activeWidget_ = dragId;
            focusedWidget_ = dragId;
        }
        // Largar em cima de outra tab: a que estava a ser arrastada passa para o lugar
        // dela (a ordem nova vale a partir do frame seguinte, quando as posições são
        // recalculadas).
        if (state->dragTab != InvalidWidgetId && state->dragTab != tabId &&
                pointer_.released[left] && contains(tabClip, pointer_.releasedPosition[left]))
            tabListMoveTo(state->order, state->dragTab, tabListIndex(state->order, tabId));
    }

    // O realce segue a escolha viva (um clique nesta tab realça-a já); o conteúdo
    // que se segue é o da tab escolhida no início do frame.
    const bool highlighted = state->selected == tabId;
    const bool selected = state->frameSelected == tabId;
    // A tab em si: a escolhida sai com o fundo do conteúdo e sem a linha de baixo.
    const Color background = highlighted ? theme_.windowBackground
                                         : (hovered ? theme_.buttonHovered : theme_.panelColor);
    drawList->addRectFilled(tabRect, background, barClip);
    drawList->addLine(Vec2(tabRect.x, tabRect.y), Vec2(tabRect.x + tabRect.width, tabRect.y),
            theme_.borderColor, barClip, 1.0f);
    if (!highlighted)
        drawList->addLine(Vec2(tabRect.x, tabRect.y + tabRect.height - 1.0f),
                Vec2(tabRect.x + tabRect.width, tabRect.y + tabRect.height - 1.0f),
                theme_.borderColor, barClip, 1.0f);
    else if ((submit.flags & TabBarFlags::DrawSelectedOverline) != 0u)
    {
        // O traço por cima da tab escolhida (é o que o DrawSelectedOverline pede).
        drawList->addLine(Vec2(tabRect.x, tabRect.y + 1.0f),
                Vec2(tabRect.x + tabRect.width, tabRect.y + 1.0f), theme_.textColor, barClip, 2.0f);
    }
    drawText(*drawList, theme_.font, text,
            Vec2(tabRect.x + padding, tabRect.y + (tabRect.height - metrics.height) * 0.5f),
            scaledFontSize(), highlighted ? theme_.textColor : theme_.labelText, barClip);
    if ((flags & TabItemFlags::UnsavedDocument) != 0u)
    {
        drawList->addCircleFilled(Vec2(tabRect.x + padding + metrics.width + metrics.height * 0.4f,
                                          tabRect.y + tabRect.height * 0.5f),
                metrics.height * 0.14f, theme_.textColor, barClip);
    }
    if (open)
    {
        if (closeHovered)
            drawList->addRectFilledRounded(closeRect, theme_.borderRadius, theme_.buttonHovered,
                    barClip);
        const Color color = closed ? theme_.textDisabled : theme_.menuSubmenuArrow;
        const float radius = closeRect.height * 0.2f;
        const float cx = closeRect.x + closeRect.width * 0.5f;
        const float cy = closeRect.y + closeRect.height * 0.5f;
        drawList->addLine(Vec2(cx - radius, cy - radius), Vec2(cx + radius, cy + radius), color,
                barClip);
        drawList->addLine(Vec2(cx + radius, cy - radius), Vec2(cx - radius, cy + radius), color,
                barClip);
    }

    if (!selected) return false;
    // A tab escolhida abre o conteúdo: os itens vão para a área por baixo da barra,
    // com a largura dela, e é o endTabItem que a fecha e mede.
    if (tabContentDepth_ >= kTabBarStackSize) return false;
    TabContentState& content = tabContent_[tabContentDepth_++];
    content.parentLayout = layout_;
    content.barDepth = tabBarDepth_;
    const Rect contentRect(submit.row.x, submit.row.y + submit.row.height, submit.row.width,
            clip.y + clip.height - (submit.row.y + submit.row.height));
    content.rect = intersect(contentRect, clip);
    content.active = true;
    layout_.origin = Vec2(contentRect.x, contentRect.y);
    layout_.cursor = layout_.origin;
    layout_.baseOriginX = contentRect.x;
    layout_.hasLastItem = false;
    layout_.hasExtent = false;
    layout_.contentExtent = Vec2(0.0f, 0.0f);
    layout_.nextItemWidth = 0.0f;
    layout_.lineTop = contentRect.y;
    layout_.lineHeight = 0.0f;
    if (scopes_) openScope(ScopeTabItem, labelText);
    return true;
}

void Context::endTabItem()
{
    if (scopes_ && !closeScope(ScopeTabItem)) return;
    if (tabContentDepth_ <= 0) return;
    TabContentState& content = tabContent_[--tabContentDepth_];
    float height = 0.0f;
    if (layout_.hasExtent) height = layout_.contentExtent.y - content.rect.y;
    if (height < 0.0f) height = 0.0f;
    content.active = false;
    layout_ = content.parentLayout;
    if (content.barDepth > 0 && content.barDepth <= tabBarDepth_)
        tabBarStack_[content.barDepth - 1].contentHeight = height + theme_.itemSpacing;
}

bool Context::tabItemOpenInCurrentBar() const
{
    return tabContentDepth_ > 0 && tabContent_[tabContentDepth_ - 1].barDepth == tabBarDepth_;
}

bool Context::tabItemButton(StringView labelText, unsigned flags)
{
    if (tabBarDepth_ <= 0 || tabItemOpenInCurrentBar()) return false;
    TabBarSubmitState& submit = tabBarStack_[tabBarDepth_ - 1];
    DrawList* drawList = currentDrawList();
    TabBarState* state = tabBars_.find(submit.id);
    if (!drawList || !state) return false;
    const StringView text = visibleLabel(labelText);
    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    const float padding = theme_.windowPadding;
    const float width = metrics.width + padding * 2.0f;
    // O botão ocupa o lugar de uma tab na faixa (na banda que os flags pedirem), mas
    // não escolhe nada nem abre conteúdo: devolve o clique e quem trata dele é o
    // chamador.
    const unsigned band = flags & (TabItemFlags::Leading | TabItemFlags::Trailing);
    const WidgetId id =
            combineIds(submit.id, combineIds(makeWidgetId(labelText), 0x54414242544eull));
    float x = submit.cursorX;
    if (band == TabItemFlags::Leading)
    {
        x = submit.tabsX + submit.leadingButtonWidth;
        submit.leadingButtonWidth += width;
    }
    else if (band == TabItemFlags::Trailing)
    {
        submit.trailingButtonWidth += width;
        x = submit.tabsX + submit.tabsWidth - submit.trailingButtonWidth;
    }
    else
    {
        // it has a place among the tabs, in the order they are submitted
        if (!tabListContains(state->seenThisFrame, id)) state->seenThisFrame.push_back(id);
        state->widths.put(id, width);
        submit.buttonsWidth += width;
        const float afterLeading =
                submit.tabsX + submit.leadingButtonWidth + submit.leadingTabWidth;
        if (submit.cursorX < afterLeading) submit.cursorX = afterLeading;
        x = submit.cursorX;
        if (const float* position = state->positions.find(id)) x = *position;
        else
            submit.cursorX += width;
    }
    const Rect rect(x, submit.row.y, width, submit.row.height);
    const Rect barClip = tabStripClip(*state, submit, band);
    const Rect tabClip = intersect(rect, barClip);
    const bool hovered = itemHovered(rect, tabClip, id);
    const bool clicked = itemClicked(rect, tabClip, id);
    // Com o aspecto de um botão: o fundo da barra quando o ponteiro não está por
    // cima, e a linha de cima e de baixo como uma tab.
    drawList->addRectFilled(rect, hovered ? theme_.buttonHovered : theme_.panelColor,
            barClip);
    drawList->addLine(Vec2(rect.x, rect.y), Vec2(rect.x + rect.width, rect.y), theme_.borderColor,
            barClip, 1.0f);
    drawList->addLine(Vec2(rect.x, rect.y + rect.height - 1.0f),
            Vec2(rect.x + rect.width, rect.y + rect.height - 1.0f), theme_.borderColor,
            barClip, 1.0f);
    drawText(*drawList, theme_.font, text,
            Vec2(rect.x + padding, rect.y + (rect.height - metrics.height) * 0.5f), scaledFontSize(),
            hovered ? theme_.textColor : theme_.labelText, barClip);
    return clicked;
}

bool Context::tabBar(StringView labelText, int& currentItem, Span<const StringView> items,
        const Rect& bounds)
{
    WindowState* window = currentWindow();
    if (!window || items.empty()) return false;

    bool changed = false;
    if (currentItem < 0 ||
            static_cast<Span<const StringView>::size_type>(currentItem) >= items.size())
    {
        currentItem = 0;
        changed = true;
    }
    const WidgetId id = makeWidgetId(labelText);
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList || rect.width <= 0.0f || rect.height <= 0.0f) return false;

    const float tabWidth = rect.width / static_cast<float>(items.size());
    registerFocusable(id, rect);
    if (hasKeyboardFocus(id))
    {
        const int previous = currentItem;
        const bool vertical = !navigationHere();
        if ((leftPressed_ || (vertical && upPressed_)) && currentItem > 0) --currentItem;
        if ((rightPressed_ || (vertical && downPressed_)) &&
                currentItem + 1 < static_cast<int>(items.size()))
            ++currentItem;
        if (currentItem != previous) navKeysUsed_ = true;
        if (homePressed_) currentItem = 0;
        if (endPressed_) currentItem = static_cast<int>(items.size()) - 1;
        changed = currentItem != previous;
    }
    for (Span<const StringView>::size_type i = 0u; i < items.size(); ++i)
    {
        const Rect tab(rect.x + tabWidth * static_cast<float>(i), rect.y,
                i + 1u == items.size()
                        ? rect.x + rect.width - (rect.x + tabWidth * static_cast<float>(i))
                        : tabWidth,
                rect.height);
        const WidgetId tabId = combineIds(id, static_cast<WidgetId>(i + 1u));
        const bool hovered = itemHovered(tab, clip, tabId);
        if (itemClicked(tab, clip, tabId, false))
        {
            focusedWidget_ = id;
            if (currentItem != static_cast<int>(i))
            {
                currentItem = static_cast<int>(i);
                changed = true;
            }
        }
        const Color background =
                static_cast<int>(i) == currentItem
                        ? theme_.selectableSelected
                        : (hovered ? theme_.selectableHovered : theme_.buttonBackground);
        drawList->addRectFilled(tab, background, clip);
        const TextMetrics metrics = measureText(theme_.font, items[i], scaledFontSize());
        drawText(*drawList, theme_.font, items[i],
                Vec2(tab.x + (tab.width - metrics.width) * 0.5f,
                        tab.y + (tab.height - metrics.height) * 0.5f),
                scaledFontSize(), theme_.buttonText, clip);
    }
    return changed;
}

namespace
{

// What a click (or an arrow) on an item does to a selection.
struct SelectAction
{
    bool clear;
    int first;
    int last;
    bool value;
};

SelectAction selectAction(int index, int count, int& anchor, bool anchorSelected, bool selected,
        bool control, bool shift, bool single)
{
    if (!single && shift && anchor >= 0 && anchor < count)
    {
        // With Control the range copies the state of the anchor and the rest stays.
        return SelectAction{!control, anchor < index ? anchor : index,
                anchor < index ? index : anchor, control ? anchorSelected : true};
    }
    anchor = index;
    if (control && !single) return SelectAction{false, index, index, !selected};
    return SelectAction{true, index, index, true};
}

void fillSelection(Span<bool>& selected, int first, int last, bool value)
{
    for (int i = first; i <= last; ++i) selected[static_cast<Span<bool>::size_type>(i)] = value;
}

} // namespace

bool Context::listBox(StringView labelText, int& currentItem, Span<const StringView> items,
        const Rect& bounds)
{
    return listBoxImpl(labelText, currentItem, Span<bool>(), false, items, bounds);
}

bool Context::listBox(StringView labelText, Span<bool> selected, Span<const StringView> items,
        const Rect& bounds)
{
    int cursor = -1;
    if (selected.size() < items.size())
        items = Span<const StringView>(items.data(), selected.size());
    return listBoxImpl(labelText, cursor, selected, true, items, bounds);
}

bool Context::listBoxImpl(StringView labelText, int& currentItem, Span<bool> selected,
        bool multiple, Span<const StringView> items, const Rect& bounds)
{
    WindowState* window = currentWindow();
    if (!window || items.empty()) return false;
    const int itemCount = static_cast<int>(items.size());
    // Several selected: the item of the keyboard and the one a range starts at.
    const WidgetId cursorId = combineIds(makeWidgetId(labelText), 0x435552534f52ull);
    const WidgetId anchorId = combineIds(makeWidgetId(labelText), 0x414e43484f52ull);
    int anchor = -1;
    if (multiple)
    {
        if (const int* kept = listScrolls_.find(cursorId)) currentItem = *kept;
        if (const int* kept = listScrolls_.find(anchorId)) anchor = *kept;
    }
    const int cursorBefore = currentItem;
    const int anchorBefore = anchor;
    const auto select = [&](int index, bool control, bool shift)
    {
        const bool anchorSelected =
                anchor >= 0 && anchor < itemCount && selected[static_cast<Span<bool>::size_type>(anchor)];
        const SelectAction action = selectAction(index, itemCount, anchor, anchorSelected,
                selected[static_cast<Span<bool>::size_type>(index)], control, shift, false);
        bool any = false;
        for (int i = action.clear ? 0 : action.first; i <= (action.clear ? itemCount - 1 : action.last); ++i)
        {
            const bool value = i >= action.first && i <= action.last ? action.value : false;
            bool& item = selected[static_cast<Span<bool>::size_type>(i)];
            any = any || item != value;
            item = value;
        }
        return any;
    };

    const bool validItem = currentItem >= 0 && static_cast<Span<const StringView>::size_type>(
                                                       currentItem) < items.size();
    const WidgetId id = makeWidgetId(labelText);
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    const Rect visible = intersect(rect, clip);
    DrawList* drawList = currentDrawList();
    if (!drawList || rect.width <= 0.0f || rect.height <= 0.0f || visible.width <= 0.0f ||
            visible.height <= 0.0f)
        return false;

    const int rowCount = static_cast<int>(rect.height / scaledWidgetHeight());
    const int visibleRows = rowCount > 0 ? rowCount : 1;
    registerFocusable(id, rect);
    const int maximumScroll = static_cast<int>(items.size()) - visibleRows;
    int* scroll = listScrolls_.find(id);
    if (!scroll)
    {
        listScrolls_.put(id, 0);
        scroll = listScrolls_.find(id);
    }
    if (!scroll) return false;
    if (*scroll < 0) *scroll = 0;
    if (*scroll > maximumScroll) *scroll = maximumScroll > 0 ? maximumScroll : 0;

    const bool hovered = pointerOver(visible);
    const bool wheelMine = ownWheelArea(id, visible, static_cast<uint32_t>(childStack_.size()) + 1u,
            maximumScroll > 0);
    if (hovered && wheelMine && pointer_.wheelY != 0.0f && maximumScroll > 0)
    {
        const int delta = pointer_.wheelY > 0.0f ? -1 : 1;
        *scroll += delta;
        if (*scroll < 0) *scroll = 0;
        if (*scroll > maximumScroll) *scroll = maximumScroll;
        pointer_.wheelY = 0.0f;
    }

    itemHovered(rect, visible, id);
    const ItemStatus listStatus = item_;
    bool changed = false;
    if (hasKeyboardFocus(id) && (upPressed_ || downPressed_ || pageUpPressed_ || pageDownPressed_ ||
                                        homePressed_ || endPressed_))
    {
        const int previous = currentItem;
        if (!validItem)
            currentItem = (upPressed_ || pageUpPressed_ || endPressed_)
                                  ? static_cast<int>(items.size()) - 1
                                  : 0;
        else
        {
            if (upPressed_ && currentItem > 0) --currentItem;
            if (downPressed_ && currentItem + 1 < static_cast<int>(items.size())) ++currentItem;
            if (pageUpPressed_) currentItem -= visibleRows;
            if (pageDownPressed_) currentItem += visibleRows;
            if (homePressed_) currentItem = 0;
            if (endPressed_) currentItem = static_cast<int>(items.size()) - 1;
        }
        if (currentItem < 0) currentItem = 0;
        if (currentItem >= static_cast<int>(items.size()))
            currentItem = static_cast<int>(items.size()) - 1;
        changed = currentItem != previous;
        if (changed) navKeysUsed_ = true;
        if (multiple && changed)
        {
            bool control = false;
            bool shift = false;
            navigationModifiers(control, shift);
            changed = (!control || shift) && select(currentItem, control, shift);
        }
        if (currentItem < *scroll) *scroll = currentItem;
        if (currentItem >= *scroll + visibleRows) *scroll = currentItem - visibleRows + 1;
    }
    if (multiple && hasKeyboardFocus(id))
    {
        const uint32_t space = static_cast<uint32_t>(KeyCode::Space);
        if (shortcut(KeyCode::A, true, false))
        {
            for (int i = 0; i < itemCount; ++i)
            {
                bool& item = selected[static_cast<Span<bool>::size_type>(i)];
                changed = changed || !item;
                item = true;
            }
        }
        else if (keyPressed_[space] && currentItem >= 0 && currentItem < itemCount)
            changed = select(currentItem, keyControl_[space], keyShift_[space]) || changed;
    }

    float scrollbarWidth = 0.0f;
    Rect scrollbar;
    Rect thumb;
    WidgetId scrollbarId = InvalidWidgetId;
    if (maximumScroll > 0)
    {
        scrollbarWidth = theme_.scrollbarWidth > 4.0f ? theme_.scrollbarWidth * 0.35f : 4.0f;
        const float fraction = static_cast<float>(visibleRows) / static_cast<float>(items.size());
        const float minimumThumb =
                theme_.scrollbarMinThumb < rect.height ? theme_.scrollbarMinThumb : rect.height;
        const float thumbHeight =
                rect.height * fraction > minimumThumb ? rect.height * fraction : minimumThumb;
        const float travel = rect.height - thumbHeight;
        const float offset =
                travel * static_cast<float>(*scroll) / static_cast<float>(maximumScroll);
        scrollbar = Rect(rect.x + rect.width - scrollbarWidth, rect.y, scrollbarWidth, rect.height);
        thumb = Rect(scrollbar.x, rect.y + offset, scrollbarWidth, thumbHeight);
        scrollbarId = combineIds(id, 0x5343524f4c4cull);
        const uint32_t left = buttonIndex(PointerButton::Left);
        const bool pressedThumb = pointerPressedIn(intersect(thumb, visible), left) &&
                                  activeWidget_ == InvalidWidgetId;
        if (pressedThumb)
        {
            activeWidget_ = scrollbarId;
            focusedWidget_ = id;
        }
        if (activeWidget_ == scrollbarId)
        {
            if (pointer_.down[left] || pointer_.pressed[left] || pointer_.released[left])
            {
                const float normalized =
                        travel > 0.0f ? clamp((pointer_.position.y - rect.y - thumb.height * 0.5f) /
                                                        travel,
                                                0.0f, 1.0f)
                                      : 0.0f;
                const int nextScroll =
                        static_cast<int>(normalized * static_cast<float>(maximumScroll) + 0.5f);
                *scroll = nextScroll < 0
                                  ? 0
                                  : (nextScroll > maximumScroll ? maximumScroll : nextScroll);
            }
            if (pointer_.released[left]) activeWidget_ = InvalidWidgetId;
        }
        thumb.y = rect.y + travel * static_cast<float>(*scroll) / static_cast<float>(maximumScroll);
    }

    drawList->addRectFilled(rect, theme_.selectableBackground, visible);
    bool rowClicked = false;
    bool rowActive = activeWidget_ == scrollbarId && scrollbarId != InvalidWidgetId;
    for (int row = 0; row < visibleRows; ++row)
    {
        const int itemIndex = *scroll + row;
        if (itemIndex >= itemCount) break;
        const Rect item(rect.x, rect.y + scaledWidgetHeight() * static_cast<float>(row),
                rect.width - scrollbarWidth, scaledWidgetHeight());
        const WidgetId itemId = combineIds(id, static_cast<WidgetId>(itemIndex + 1));
        const bool itemHoveredValue = subItemHovered(item, visible, itemId);
        if (itemClicked(item, visible, itemId, false))
        {
            rowClicked = true;
            if (multiple)
            {
                const uint32_t left = buttonIndex(PointerButton::Left);
                changed = select(itemIndex, pointer_.pressedControl[left],
                                  pointer_.pressedShift[left]) || changed;
                currentItem = itemIndex;
            }
            else if (currentItem != itemIndex)
            {
                currentItem = itemIndex;
                changed = true;
            }
            focusedWidget_ = id;
        }
        if (activeWidget_ == itemId) rowActive = true;
        const bool chosen = multiple ? selected[static_cast<Span<bool>::size_type>(itemIndex)]
                                     : itemIndex == currentItem;
        if (chosen || itemHoveredValue)
            drawList->addRectFilled(item,
                    chosen ? theme_.selectableSelected : theme_.selectableHovered, visible);
        if (multiple && itemIndex == currentItem && focusedWidget_ == id)
            drawList->addRect(item, theme_.focusColor, visible);
        const TextMetrics metrics = measureText(theme_.font,
                items[static_cast<Span<const StringView>::size_type>(itemIndex)], scaledFontSize());
        drawText(*drawList, theme_.font,
                items[static_cast<Span<const StringView>::size_type>(itemIndex)],
                Vec2(item.x + theme_.windowPadding * 0.5f,
                        item.y + (item.height - metrics.height) * 0.5f),
                scaledFontSize(), theme_.labelText, visible);
    }

    if (maximumScroll > 0)
    {
        paintScrollbar(*drawList, scrollbar, thumb, theme_.inputBg, visible, scrollbarId);
    }
    if (multiple && currentItem != cursorBefore) listScrolls_.put(cursorId, currentItem);
    if (multiple && anchor != anchorBefore) listScrolls_.put(anchorId, anchor);
    item_ = listStatus;
    lastItemId_ = id;
    item_.clicked = rowClicked;
    item_.edited = changed;
    item_.focused = focusedWidget_ == id;
    item_.active = item_.active || rowActive;
    return changed;
}

bool Context::comboBox(StringView labelText, int& currentItem, Span<const StringView> items,
        const Rect& bounds, unsigned flags)
{
    WindowState* window = currentWindow();
    if (!window || items.empty()) return false;

    const bool validItem = currentItem >= 0 && static_cast<Span<const StringView>::size_type>(
                                                       currentItem) < items.size();

    const WidgetId id = makeWidgetId(labelText);
    Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList) return false;
    const float givenWidth = rect.width;
    if (flags != ComboFlags::None)
        rect.width = comboHeaderWidth(
                validItem ? items[static_cast<Span<const StringView>::size_type>(currentItem)]
                          : StringView(),
                givenWidth, rect.height, flags);

    bool changed = false;
    // With navigation the arrows walk past a closed combo; Enter opens it.
    if (hasKeyboardFocus(id) && (upPressed_ || downPressed_ || homePressed_ || endPressed_) &&
            (!navigationHere() || openCombo_ == id))
    {
        navKeysUsed_ = true;
        const int previous = currentItem;
        if (!validItem)
            currentItem = (upPressed_ || endPressed_) ? static_cast<int>(items.size()) - 1 : 0;
        else
        {
            if (upPressed_ && currentItem > 0) --currentItem;
            if (downPressed_ && currentItem + 1 < static_cast<int>(items.size())) ++currentItem;
            if (homePressed_) currentItem = 0;
            if (endPressed_) currentItem = static_cast<int>(items.size()) - 1;
        }
        changed = currentItem != previous;
    }
    const bool shown = currentItem >= 0 &&
                       static_cast<Span<const StringView>::size_type>(currentItem) < items.size();

    const bool hovered = itemHovered(rect, clip, id);
    if (itemClicked(rect, clip, id)) openCombo_ = openCombo_ == id ? InvalidWidgetId : id;
    if (changed) item_.edited = true;
    const ItemStatus headerStatus = item_;

    // The arrows may have changed the item, and with it the fitted width.
    if (changed && (flags & ComboFlags::WidthFitPreview) != 0u)
        rect.width = comboHeaderWidth(
                shown ? items[static_cast<Span<const StringView>::size_type>(currentItem)]
                      : StringView(),
                givenWidth, rect.height, flags);
    if (logOut_ || !outOfView(rect, clip))
        drawComboHeader(*drawList, rect,
            shown ? items[static_cast<Span<const StringView>::size_type>(currentItem)]
                  : StringView(),
            hovered, clip, flags);

    if (openCombo_ != id) return changed;

    const int itemCount = static_cast<int>(items.size());
    const float rowHeight = rect.height;
    const Rect screen = popupClipRect();
    const int maxRows = itemCount < 8 ? itemCount : 8;
    const int rowsBelow =
            static_cast<int>((screen.y + screen.height - (rect.y + rect.height)) / rowHeight);
    const int rowsAbove = static_cast<int>((rect.y - screen.y) / rowHeight);
    bool openAbove = false;
    int visibleRows = maxRows;
    if (rowsBelow < maxRows)
    {
        if (rowsAbove >= maxRows) openAbove = true;
        else if (rowsAbove > rowsBelow)
        {
            openAbove = true;
            visibleRows = rowsAbove;
        }
        else
            visibleRows = rowsBelow;
    }
    if (visibleRows < 1) visibleRows = 1;
    const float popupHeight = rowHeight * static_cast<float>(visibleRows);
    float popupWidth = rect.width;
    if ((flags & ComboFlags::NoPreview) != 0u)
        popupWidth = larger(givenWidth, rect.width);
    else if ((flags & ComboFlags::WidthFitPreview) != 0u)
    {
        // The header follows the chosen item: the list has to hold the longest one.
        for (Span<const StringView>::size_type i = 0; i < items.size(); ++i)
            popupWidth = larger(popupWidth,
                    measureText(theme_.font, items[i], scaledFontSize()).width +
                            theme_.windowPadding +
                            (itemCount > visibleRows ? theme_.scrollbarWidth : 0.0f));
    }
    float popupX = rect.x;
    if ((flags & ComboFlags::PopupAlignLeft) != 0u)
        popupX = larger(rect.right() - popupWidth, screen.x);
    const Rect popup(popupX, openAbove ? rect.y - popupHeight : rect.y + rect.height, popupWidth,
            popupHeight);
    const Rect popupClip = intersect(popup, screen);
    const uint32_t left = buttonIndex(PointerButton::Left);
    if (pointer_.pressed[left] && !contains(rect, pointer_.pressedPosition[left]) &&
            !contains(popupClip, pointer_.pressedPosition[left]))
    {
        openCombo_ = InvalidWidgetId;
        return false;
    }

    const WidgetId scrollId = combineIds(id, 0x434f4d424f4c4953ull);
    int* scroll = listScrolls_.find(scrollId);
    if (!scroll)
    {
        listScrolls_.put(scrollId, 0);
        scroll = listScrolls_.find(scrollId);
    }
    if (!scroll) return changed;
    const int maximumScroll = itemCount - visibleRows;
    const bool justOpened = openComboFrame_ + 1u != frameNumber_;
    if (shown && (justOpened || changed))
    {
        if (currentItem < *scroll) *scroll = currentItem;
        if (currentItem >= *scroll + visibleRows) *scroll = currentItem - visibleRows + 1;
    }
    if (maximumScroll > 0 && !inputBlockedByModal() && contains(popupClip, pointer_.position) &&
            ownWheelArea(scrollId, popupClip, static_cast<uint32_t>(childStack_.size()) + 1u,
                    true) &&
            pointer_.wheelY != 0.0f)
    {
        *scroll += pointer_.wheelY > 0.0f ? -1 : 1;
        pointer_.wheelY = 0.0f;
    }
    if (*scroll > maximumScroll) *scroll = maximumScroll > 0 ? maximumScroll : 0;
    if (*scroll < 0) *scroll = 0;

    openComboFrame_ = frameNumber_;
    popupWindow_ = currentWindow_;
    comboBounds_ = intersect(rect, clip);
    comboPopupBounds_ = popupClip;

    DrawList& popupDrawList = window->overlayDrawList;
    popupDrawList.addRectFilled(popup, theme_.selectableBackground, popupClip);
    comboItemsSubmitted_ = true;
    float scrollbarWidth = 0.0f;
    if (maximumScroll > 0)
    {
        scrollbarWidth = theme_.scrollbarWidth > 4.0f ? theme_.scrollbarWidth * 0.35f : 4.0f;
        const float fraction = static_cast<float>(visibleRows) / static_cast<float>(itemCount);
        const float minimumThumb =
                theme_.scrollbarMinThumb < popup.height ? theme_.scrollbarMinThumb : popup.height;
        const float thumbHeight =
                popup.height * fraction > minimumThumb ? popup.height * fraction : minimumThumb;
        const float travel = popup.height - thumbHeight;
        const Rect bar(popup.x + popup.width - scrollbarWidth, popup.y, scrollbarWidth,
                popup.height);
        Rect thumb(bar.x,
                popup.y + travel * static_cast<float>(*scroll) / static_cast<float>(maximumScroll),
                scrollbarWidth, thumbHeight);
        const WidgetId scrollbarId = combineIds(scrollId, 0x5343524f4c4cull);
        if (pointerPressedIn(intersect(thumb, popupClip), left) && activeWidget_ == InvalidWidgetId)
        {
            activeWidget_ = scrollbarId;
            focusedWidget_ = id;
        }
        if (activeWidget_ == scrollbarId)
        {
            if (pointer_.down[left] || pointer_.pressed[left] || pointer_.released[left])
            {
                const float normalized =
                        travel > 0.0f
                                ? clamp((pointer_.position.y - popup.y - thumb.height * 0.5f) /
                                                  travel,
                                          0.0f, 1.0f)
                                : 0.0f;
                *scroll = static_cast<int>(normalized * static_cast<float>(maximumScroll) + 0.5f);
            }
            if (pointer_.released[left]) activeWidget_ = InvalidWidgetId;
        }
        thumb.y =
                popup.y + travel * static_cast<float>(*scroll) / static_cast<float>(maximumScroll);
        paintScrollbar(popupDrawList, bar, thumb, theme_.inputBg, popupClip, scrollbarId);
    }
    for (int row = 0; row < visibleRows; ++row)
    {
        const int i = *scroll + row;
        if (i >= itemCount) break;
        const Span<const StringView>::size_type index =
                static_cast<Span<const StringView>::size_type>(i);
        const Rect item(popup.x, popup.y + rowHeight * static_cast<float>(row),
                popup.width - scrollbarWidth, rowHeight);
        const WidgetId itemId = combineIds(id, static_cast<WidgetId>(i + 1));
        const bool itemHoveredValue = subItemHovered(item, popupClip, itemId);
        if (itemClicked(item, popupClip, itemId, false))
        {
            currentItem = i;
            focusedWidget_ = id;
            openCombo_ = InvalidWidgetId;
            comboItemsSubmitted_ = false;
            item_ = headerStatus;
            lastItemId_ = id;
            item_.clicked = true;
            item_.edited = true;
            item_.focused = true;
            return true;
        }
        if (itemHoveredValue || i == currentItem)
            popupDrawList.addRectFilled(item,
                    i == currentItem ? theme_.selectableSelected : theme_.selectableHovered,
                    popupClip);

        const TextMetrics itemMetrics = measureText(theme_.font, items[index], scaledFontSize());
        drawText(popupDrawList, theme_.font, items[index],
                Vec2(item.x + theme_.windowPadding * 0.5f,
                        item.y + (item.height - itemMetrics.height) * 0.5f),
                scaledFontSize(), theme_.labelText, popupClip);
    }
    comboItemsSubmitted_ = false;
    item_ = headerStatus;
    lastItemId_ = id;
    item_.focused = focusedWidget_ == id;
    return changed;
}

bool Context::beginMultiSelect(Span<bool> selected, unsigned flags)
{
    if (!currentWindow() || multiSelect_.active) return false;
    multiSelect_.byRequest = false;
    multiSelect_.selected = selected;
    return beginMultiSelectImpl(combineIds(static_cast<WidgetId>(
                                                   reinterpret_cast<uintptr_t>(selected.data())),
                                        0x53454c454354ull),
            static_cast<int>(selected.size()), flags);
}

bool Context::beginMultiSelect(StringView idText, int itemCount, unsigned flags)
{
    if (!currentWindow() || multiSelect_.active) return false;
    multiSelect_.byRequest = true;
    multiSelect_.selected = Span<bool>();
    return beginMultiSelectImpl(makeWidgetId(idText), itemCount > 0 ? itemCount : 0, flags);
}

bool Context::beginMultiSelectImpl(WidgetId owner, int count, unsigned flags)
{
    MultiSelectState& state = multiSelect_;
    state.active = true;
    if (scopes_) openScope(ScopeMultiSelect);
    state.flags = flags;
    state.owner = owner;
    state.count = count;
    state.nextIndex = 0;
    state.lastSelected = false;
    state.lastToggled = false;
    state.requests.clear();
    state.plainRequests = 0u;
    if (!virtualListStack_.empty() && !childStack_.empty() &&
            virtualListStack_.back().childId == childStack_.back().id)
        state.nextIndex = virtualListStack_.back().first;
    // Two blocks over the same items share the owner: the press waits for the next frame.
    if (state.boxOwner == owner && !(state.boxPending && state.boxFrame == frameNumber_))
    {
        // A press nobody took, not even an item submitted after the block.
        if (state.boxPending && activeWidget_ == InvalidWidgetId)
        {
            state.box = true;
            activeWidget_ = combineIds(makeWidgetId("##box"), 0x424f5853454cull);
            if (state.byRequest && !state.boxAdds && count > 0) requestSelection(0, count - 1, false);
        }
        state.boxPending = false;
        if (state.box)
        {
            const Vec2 from(state.boxStart.x + layout_.origin.x,
                    state.boxStart.y + layout_.origin.y - scrollY());
            const Vec2 to = pointer_.position;
            state.boxRect = Rect(from.x < to.x ? from.x : to.x, from.y < to.y ? from.y : to.y,
                    fabsf(to.x - from.x), fabsf(to.y - from.y));
        }
    }
    if (count == 0) return true;

    // With several lists in a window the keys are for the one used last.
    if (state.anchorOwner == owner) state.anchorFrame = frameNumber_;
    const bool mine = state.anchorOwner == owner || state.anchorOwner == InvalidWidgetId ||
                      state.anchorFrame + 1u < frameNumber_;
    if (!mine || currentWindow_ != focusedWindow_) return true;
    const bool typing = textFieldHadKeyboard_ || wantsTextInput_;
    if (!typing && (flags & (MultiSelectFlags::NoSelectAll | MultiSelectFlags::SingleSelect)) == 0u &&
            shortcut(KeyCode::A, true, false))
        requestSelection(0, count - 1, true);
    else if ((flags & MultiSelectFlags::ClearOnEscape) != 0u && escapePressed_)
    {
        requestSelection(0, count - 1, false);
        state.anchor = -1;
    }
    return true;
}

// Written at once when the block has the selection, otherwise left for the application.
void Context::requestSelection(int first, int last, bool selected, bool fromBox)
{
    MultiSelectState& state = multiSelect_;
    if (!state.byRequest)
    {
        fillSelection(state.selected, first, last, selected);
        return;
    }
    if (fromBox && state.requests.size() > state.plainRequests)
    {
        SelectionRequest& previous = state.requests.back();
        if (previous.selected == selected && previous.last + 1 == first)
        {
            previous.last = last;
            return;
        }
    }
    SelectionRequest request;
    request.first = first;
    request.last = last;
    request.selected = selected;
    state.requests.push_back(request);
    if (!fromBox) ++state.plainRequests;
}

void Context::endMultiSelect()
{
    if (scopes_ && !closeScope(ScopeMultiSelect)) return;
    MultiSelectState& state = multiSelect_;
    if (state.active && (state.flags & MultiSelectFlags::BoxSelect) != 0u)
    {
        const uint32_t left = buttonIndex(PointerButton::Left);
        const Rect clip = contentClip();
        const WidgetId boxId = combineIds(makeWidgetId("##box"), 0x424f5853454cull);
        if (!state.box && activeWidget_ == InvalidWidgetId && itemPressedIn(clip, left) &&
                currentWindowReceivesPointer())
        {
            state.boxPending = true;
            state.boxFrame = frameNumber_;
            // In the content, so the corner moves along when it scrolls.
            state.boxOwner = state.owner;
            state.boxStart = Vec2(pointer_.pressedPosition[left].x - layout_.origin.x,
                    pointer_.pressedPosition[left].y - layout_.origin.y + scrollY());
            state.boxAdds = pointer_.pressedControl[left] || pointer_.pressedShift[left];
            // By request: the items the box itself has selected, none so far.
            state.boxBase.clear();
            state.boxBase.resize(static_cast<ct::Vector<uint8_t>::size_type>(state.count), 0u);
            if (!state.byRequest && state.boxAdds)
                for (int i = 0; i < state.count; ++i)
                    if (state.selected[static_cast<Span<bool>::size_type>(i)])
                        state.boxBase[static_cast<ct::Vector<uint8_t>::size_type>(i)] = 1u;
        }
        if (state.box && state.boxOwner == state.owner)
        {
            const Vec2 to = pointer_.position;
            if (pointer_.released[left] || !pointer_.down[left] || activeWidget_ != boxId)
            {
                state.box = false;
                if (activeWidget_ == boxId) activeWidget_ = InvalidWidgetId;
            }
            else if (DrawList* drawList = currentDrawList())
            {
                Color fill = theme_.focusColor;
                fill.a = 40u;
                drawList->addRectFilled(state.boxRect, fill, clip);
                drawList->addRect(state.boxRect, theme_.focusColor, clip);
                // Past the edge the content follows the pointer.
                const float beyond = to.y > clip.bottom() ? to.y - clip.bottom()
                                     : to.y < clip.y      ? to.y - clip.y
                                                          : 0.0f;
                if (beyond != 0.0f)
                    setScrollY(clamp(scrollY() + beyond * 0.25f, 0.0f, maximumScrollY()));
            }
        }
    }
    state.active = false;
    state.selected = Span<bool>();
}

Span<const Context::SelectionRequest> Context::multiSelectRequests() const
{
    return Span<const SelectionRequest>(multiSelect_.requests.data(), multiSelect_.requests.size());
}

void Context::setNextSelectionIndex(int index)
{
    if (multiSelect_.active) multiSelect_.nextIndex = index;
}

bool Context::isItemSelected() const
{
    return multiSelect_.lastSelected;
}

bool Context::isItemToggledSelection() const
{
    return multiSelect_.lastToggled;
}

// The modifiers of the arrow (or Home, End, Page) pressed in this frame.
void Context::navigationModifiers(bool& control, bool& shift) const
{
    static const KeyCode keys[] = { KeyCode::Up, KeyCode::Down, KeyCode::Left, KeyCode::Right,
        KeyCode::Home, KeyCode::End, KeyCode::PageUp, KeyCode::PageDown };
    control = false;
    shift = false;
    for (KeyCode key: keys)
    {
        const uint32_t index = static_cast<uint32_t>(key);
        if (!keyPressed_[index]) continue;
        control = control || keyControl_[index];
        shift = shift || keyShift_[index];
    }
}

// An item of the block: selects it as the pointer, the arrows, Enter or Space ask, and
// tells whether it is selected now.
bool Context::applyMultiSelectClick(WidgetId id, bool selected, bool clicked)
{
    MultiSelectState& state = multiSelect_;
    const int index = state.nextIndex;
    state.lastSelected = false;
    state.lastToggled = false;
    if (index < 0 || index >= state.count) return false;
    ++state.nextIndex;
    const ct::Vector<uint8_t>::size_type at = static_cast<ct::Vector<uint8_t>::size_type>(index);

    bool before = selected;
    if (!state.byRequest) before = state.selected[static_cast<Span<bool>::size_type>(index)];
    else
    {
        // What was asked earlier in this frame already shows.
        for (ct::Vector<SelectionRequest>::size_type i = 0u; i < state.plainRequests; ++i)
            if (index >= state.requests[i].first && index <= state.requests[i].last)
                before = state.requests[i].selected;
    }
    bool value = before;

    const uint32_t left = buttonIndex(PointerButton::Left);
    const uint32_t space = static_cast<uint32_t>(KeyCode::Space);
    const uint32_t enter = static_cast<uint32_t>(KeyCode::Enter);
    bool control = pointer_.pressedControl[left];
    bool shift = pointer_.pressedShift[left];
    bool act = clicked;
    if (clicked && !pointer_.released[left])
    {
        control = keyPressed_[enter] && keyControl_[enter];
        shift = keyPressed_[enter] && keyShift_[enter];
    }
    else if (!clicked && focusedWidget_ == id && keyPressed_[space] && !item_.disabled)
    {
        act = true;
        control = keyControl_[space];
        shift = keyShift_[space];
    }
    else if (!clicked && navMovedTo_ == id && (state.flags & MultiSelectFlags::NoAutoSelect) == 0u)
    {
        act = !navMovedControl_ || navMovedShift_;
        control = navMovedControl_;
        shift = navMovedShift_;
    }

    if (act)
    {
        const bool own = state.anchorOwner == state.owner;
        int anchor = own ? state.anchor : -1;
        const bool anchorSelected =
                state.byRequest || anchor < 0 || anchor >= state.count
                        ? state.anchorSelected
                        : state.selected[static_cast<Span<bool>::size_type>(anchor)];
        const SelectAction action = selectAction(index, state.count, anchor, anchorSelected, before,
                control, shift && (state.flags & MultiSelectFlags::NoRangeSelect) == 0u,
                (state.flags & MultiSelectFlags::SingleSelect) != 0u);
        if (!own || anchor != state.anchor || anchor == index) state.anchorSelected = action.value;
        state.anchor = anchor;
        state.anchorOwner = state.owner;
        state.anchorFrame = frameNumber_;
        if (action.clear) requestSelection(0, state.count - 1, false);
        requestSelection(action.first, action.last, action.value);
        value = action.value;
    }
    else if (state.box && state.boxOwner == state.owner && at < state.boxBase.size())
    {
        const Rect& row = item_.bounds;
        const Rect& area = state.boxRect;
        const bool touched = row.x < area.right() && area.x < row.right() && row.y < area.bottom() &&
                             area.y < row.bottom();
        if (!state.byRequest) value = touched || state.boxBase[at] != 0u;
        else if (touched && !before)
        {
            state.boxBase[at] = 1u;
            value = true;
        }
        else if (!touched && state.boxBase[at] != 0u)
        {
            state.boxBase[at] = 0u;
            value = false;
        }
        if (value != before) requestSelection(index, index, value, true);
    }
    state.lastToggled = value != before;
    state.lastSelected = value;
    return value;
}

void Context::openPopup(StringView idText)
{
    openPopup(idText, pointer_.position);
}

void Context::openPopup(StringView idText, const Vec2& position)
{
    openPopupSized(idText, position, Vec2(0.0f, 0.0f));
}

void Context::openPopup(StringView idText, const Vec2& position, const Vec2& size)
{
    openPopupSized(idText, position, size);
}

void Context::openPopup(StringView idText, unsigned flags)
{
    if ((flags & PopupFlags::NoOpenOverExistingPopup) != 0u && anyPopupOpen()) return;
    if ((flags & PopupFlags::AtCursor) != 0u) openPopup(idText, layout_.cursor);
    else
        openPopup(idText);
}

int Context::findPopup(WidgetId id) const
{
    for (int i = popupDepth_ - 1; i >= 0; --i)
        if (popups_[i].open && popups_[i].id == id) return i;
    return -1;
}

bool Context::anyPopupOpen() const
{
    for (int i = 0; i < popupDepth_; ++i)
        if (popups_[i].open) return true;
    return false;
}

void Context::closePopupAt(int index)
{
    if (index < 0 || index >= popupDepth_) return;
    // O popup e os que estão por cima dele saem juntos: um filho sem pai não é popup
    // de nada.
    for (int i = index; i < popupDepth_; ++i) popups_[i] = PopupEntry();
    popupDepth_ = index;
    if (popupContentIndex_ > index) popupContentIndex_ = -1;
}

void Context::openPopupSized(StringView idText, const Vec2& position, const Vec2& size)
{
    if (idText.empty()) return;
    const WidgetId id = hashText(idText);
    // Um popup já aberto fica onde está na pilha: é a ordem em que foram abertos
    // que diz qual está por cima.
    int index = -1;
    for (int i = 0; i < popupDepth_; ++i)
        if (popups_[i].id == id) index = i;
    if (index < 0)
    {
        if (popupDepth_ >= kPopupStackSize) return;
        index = popupDepth_++;
        popups_[index] = PopupEntry();
        popups_[index].id = id;
    }
    PopupEntry& entry = popups_[index];
    if (debug_)
    {
        debugLabel(idText);
        debugSubmit(id, 0u);
    }
    entry.open = true;
    entry.modal = false;
    entry.position = position;
    // A largura é pedida, não medida: os itens de um popup esticam-se à largura que
    // têm (é o que o ImGui faz com um Selectable), por isso medir a largura do
    // conteúdo e alargar a caixa com ela fazia a caixa crescer sem fim - cada frame
    // dava itens mais largos, que davam uma caixa mais larga. A altura é medida (um
    // label, um separador e um botão têm a altura que têm), e uma altura pedida vale
    // já.
    entry.width = size.x > 0.0f ? size.x : 0.0f;
    if (size.y > 0.0f)
    {
        entry.measured = Vec2(0.0f, size.y);
        entry.measuredThisFrame = true;
    }
    entry.frame = frameNumber_;
}

bool Context::beginPopup(StringView idText)
{
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    if (!window || !drawList || idText.empty()) return false;
    const int index = findPopup(hashText(idText));
    if (index < 0) return false;
    PopupEntry& entry = popups_[index];
    const Rect screen = popupClipRect();
    const uint32_t left = buttonIndex(PointerButton::Left);
    // Um clique fora e o Escape fecham só o popup de cima.
    bool insideChild = false;
    for (int i = index + 1; i < popupDepth_ && !insideChild; ++i)
        insideChild = contains(popups_[i].boundsAtFrameStart, pointer_.pressedPosition[left]) ||
                      contains(popups_[i].bounds, pointer_.pressedPosition[left]);
    const Rect outside(entry.frame == frameNumber_ && entry.wasOpenAtFrameStart
                               ? entry.boundsAtFrameStart
                               : entry.bounds);
    // Um menu aberto por cima do popup é dele: o clique nos itens não fecha o popup.
    const bool insideOpenMenu =
            menuWasOpenAtFrameStart_ &&
            (contains(menuPopupBoundsAtFrameStart_, pointer_.pressedPosition[left]) ||
                    insideSubMenus(pointer_.pressedPosition[left]));
    if ((escapePressed_ && index == popupDepth_ - 1) ||
            (pointer_.pressed[left] && !contains(outside, pointer_.pressedPosition[left]) &&
                    !insideChild && !insideOpenMenu))
    {
        closePopupAt(index);
        return false;
    }

    const float padding = theme_.windowPadding;
    float width = entry.width > 0.0f ? entry.width : theme_.menuMinWidth;
    float height = entry.measuredThisFrame ? entry.measured.y + padding * 2.0f : 0.0f;
    if (width < 1.0f) width = theme_.menuMinWidth;
    if (height < scaledWidgetHeight() + padding * 2.0f)
        height = scaledWidgetHeight() + padding * 2.0f;
    float x = entry.position.x;
    float y = entry.position.y;
    if (x + width > screen.x + screen.width) x = screen.x + screen.width - width;
    if (y + height > screen.y + screen.height) y = entry.position.y - height;
    if (x < screen.x) x = screen.x;
    if (y < screen.y) y = screen.y;
    entry.bounds = Rect(x, y, width, height);
    window->overlayDrawList.addRectFilled(entry.bounds, theme_.menuBg, screen);
    window->overlayDrawList.addRect(entry.bounds, theme_.menuBorder, screen);
    entry.frame = frameNumber_;
    entry.window = currentWindow_;
    return beginPopupBody(index, popupContentIndex_, entry.bounds, padding, padding);
}

bool Context::beginPopupBody(int index, int outer, const Rect& bounds, float insetTop,
        float padding)
{
    const int depth = popupContentDepth_;
    beginPopupContent(bounds, insetTop, padding);
    if (popupContentDepth_ == depth)
    {
        popupContentIndex_ = outer;
        return false;
    }
    PopupContentState& content = popupContents_[popupContentDepth_ - 1];
    content.isPopup = true;
    content.outerPopupIndex = outer;
    popupContentIndex_ = index;
    if (scopes_) openScope(ScopePopup);
    return true;
}

void Context::endPopup()
{
    if (scopes_ && !closeScope(ScopePopup)) return;
    if (popupContentDepth_ == 0 || !popupContents_[popupContentDepth_ - 1].isPopup) return;
    const int outer = popupContents_[popupContentDepth_ - 1].outerPopupIndex;
    if (popupContentIndex_ >= 0) measurePopup(popups_[popupContentIndex_]);
    popupContentIndex_ = outer < popupDepth_ ? outer : -1;
    endPopupContent();
}

void Context::measurePopup(PopupEntry& entry)
{
    const float padding = theme_.windowPadding;
    float width = 0.0f;
    float height = 0.0f;
    if (layout_.hasExtent)
    {
        width = layout_.contentExtent.x - layout_.baseOriginX;
        height = layout_.contentExtent.y - layout_.origin.y;
    }
    if (width < 0.0f) width = 0.0f;
    if (height < 0.0f) height = 0.0f;
    // A altura é sempre medida; a largura só vale para um modal (a de um popup
    // comum é a que foi pedida no openPopup - ver lá).
    entry.measured = Vec2(0.0f, height);
    entry.measuredWidth = width;
    entry.measuredThisFrame = true;
    // A caixa deste frame é a do anterior: o que o chamador submeteu agora só vale
    // para o próximo (é o mesmo contrato do combo). A borda, essa, sai já no sítio
    // certo para o conteúdo que lá está.
    const Rect screen = popupClipRect();
    if (entry.modal)
    {
        const Rect box(entry.bounds.x, entry.bounds.y, entry.bounds.width,
                height + theme_.windowPadding * 2.0f + scaledTitleBarHeight() > entry.bounds.height
                        ? height + theme_.windowPadding * 2.0f + scaledTitleBarHeight()
                        : entry.bounds.height);
        modalPopupDrawList_.addRect(box, theme_.menuBorder, screen);
    }
    else if (WindowState* window = currentWindow())
    {
        const Rect box(entry.bounds.x, entry.bounds.y, entry.bounds.width,
                height + padding * 2.0f > entry.bounds.height ? height + padding * 2.0f
                                                              : entry.bounds.height);
        window->overlayDrawList.addRect(box, theme_.menuBorder, screen);
    }
}

void Context::closeCurrentPopup()
{
    // O popup fecha-se já (o ponteiro deixa de lhe pertencer neste frame); o corpo
    // fica aberto até ao endPopup, que é quem o fecha. Quem fecha é o popup de que
    // se está a submeter o corpo, que é o de cima.
    if (popupContentIndex_ < 0) return;
    popups_[popupContentIndex_].open = false;
    popups_[popupContentIndex_].frame = 0u;
}

bool Context::isPopupOpen(StringView idText) const
{
    return !idText.empty() && findPopup(hashText(idText)) >= 0;
}

bool Context::isPopupOpen(StringView idText, unsigned flags) const
{
    if ((flags & PopupFlags::AnyPopupId) != 0u) return anyPopupOpen();
    return isPopupOpen(idText);
}

bool Context::beginPopupModal(StringView titleText, bool* open)
{
    WindowState* window = currentWindow();
    if (!window || titleText.empty()) return false;
    const int index = findPopup(hashText(titleText));
    if (index < 0) return false;
    PopupEntry& entry = popups_[index];
    const Rect viewport = popupClipRect();
    const float padding = theme_.windowPadding;
    const float titleHeight = scaledTitleBarHeight();
    const bool measured = entry.measuredThisFrame;
    float width = measured ? entry.measuredWidth + padding * 2.0f : theme_.menuMinWidth;
    float height = measured ? entry.measured.y + padding * 2.0f : scaledWidgetHeight() * 2.0f;
    width += 0.0f;
    height += titleHeight;
    if (width < theme_.menuMinWidth) width = theme_.menuMinWidth;
    if (height < titleHeight + scaledWidgetHeight() + padding * 2.0f)
        height = titleHeight + scaledWidgetHeight() + padding * 2.0f;
    const float x = (viewport.width - width) * 0.5f;
    const float y = (viewport.height - height) * 0.5f;
    entry.bounds =
            Rect(x > viewport.x ? x : viewport.x, y > viewport.y ? y : viewport.y, width, height);
    modalPopupDrawList_.addRectFilled(viewport, theme_.dialogScrim, viewport);
    entry.modal = true;
    entry.frame = frameNumber_;
    entry.window = currentWindow_;
    const int outer = popupContentIndex_;
    popupContentIndex_ = index;
    modalPopupDrawList_.addRectFilled(entry.bounds, theme_.menuBg, viewport);
    modalPopupDrawList_.addRect(entry.bounds, theme_.menuBorder, viewport);
    const Rect titleBar(entry.bounds.x, entry.bounds.y, entry.bounds.width, titleHeight);
    modalPopupDrawList_.addRectFilled(titleBar, theme_.titleBarBackground, viewport);
    const float closeSize = titleHeight - theme_.padding * 0.5f;
    const Rect closeRect(titleBar.x + titleBar.width - closeSize - theme_.padding * 0.25f,
            titleBar.y + (titleHeight - closeSize) * 0.5f, closeSize, closeSize);
    if (open)
    {
        const WidgetId closeId = combineIds(entry.id, 0x4d4f44414c434c58ull);
        const bool closeHovered = itemHovered(closeRect, viewport, closeId);
        if (itemClicked(closeRect, viewport, closeId, false))
        {
            *open = false;
            closePopupAt(index);
            popupContentIndex_ = outer;
            return false;
        }
        if (closeHovered)
            modalPopupDrawList_.addRectFilled(closeRect, theme_.buttonHovered, viewport);
        const float cx = closeRect.x + closeRect.width * 0.5f;
        const float cy = closeRect.y + closeRect.height * 0.5f;
        const float radius = closeRect.height * 0.2f;
        const Color color = closeHovered ? theme_.buttonText : theme_.labelText;
        modalPopupDrawList_.addLine(Vec2(cx - radius, cy - radius), Vec2(cx + radius, cy + radius),
                color, viewport);
        modalPopupDrawList_.addLine(Vec2(cx + radius, cy - radius), Vec2(cx - radius, cy + radius),
                color, viewport);
    }
    const TextMetrics metrics = measureText(theme_.font, titleText, scaledFontSize());
    drawText(modalPopupDrawList_, theme_.font, titleText,
            Vec2(titleBar.x + padding, titleBar.y + (titleHeight - metrics.height) * 0.5f),
            scaledFontSize(), theme_.labelText, viewport);
    // Um modal fecha com o Escape, não com o clique fora.
    if (escapePressed_ && index == popupDepth_ - 1)
    {
        closePopupAt(index);
        popupContentIndex_ = outer;
        return false;
    }
    return beginPopupBody(index, outer, entry.bounds, titleHeight, padding);
}

void Context::beginPopupContent(const Rect& popupBounds, float insetTop, float padding)
{
    if (popupContentDepth_ >= kPopupContentStackSize) return;
    PopupContentState& entry = popupContents_[popupContentDepth_++];
    entry.isPopup = false;
    entry.outerPopupIndex = -1;
    // Guarda o layout de fora (o do pai, se este menu está dentro de outro): os
    // itens do pai continuam depois deste contentor fechar.
    entry.layout = layout_;
    entry.clip = popupContentClip();
    entry.width = popupContentWidth();
    // O conteúdo do menu sai na sobreposição da janela (é o que o põe por cima dela
    // e a par dos itens do menu) e o limite é o popup. A altura do popup só se sabe
    // no fim (cresce com os itens), por isso o clip é a largura do popup e o resto
    // do ecrã para baixo - o rect que o endMenu desenha é que fica no tamanho certo.
    const Rect screen = popupClipRect();
    const float contentTop = popupBounds.y + insetTop;
    const float screenBottom = screen.y + screen.height;
    const float clipHeight = screenBottom > contentTop ? screenBottom - contentTop : 0.0f;
    const float contentWidth = popupBounds.width - padding * 2.0f;
    setPopupContentBounds(
            intersect(Rect(popupBounds.x, contentTop, popupBounds.width, clipHeight), screen),
            contentWidth > 1.0f ? contentWidth : 1.0f);
    // Sem margem: os itens de um menu são faixas encostadas às bordas do popup (o
    // texto já leva o menuItemPadX), e um widget de layout lá dentro segue a mesma
    // regra - com margem, todos os menus existentes mudavam de sítio. Um modal é o
    // contrário: tem a margem da janela e começa por baixo da barra do título.
    layout_.origin = Vec2(popupBounds.x + padding, contentTop);
    layout_.cursor = layout_.origin;
    layout_.baseOriginX = layout_.origin.x;
    layout_.hasLastItem = false;
    layout_.hasExtent = false;
    layout_.contentExtent = Vec2(0.0f, 0.0f);
    layout_.nextItemWidth = 0.0f;
    layout_.lineTop = layout_.origin.y;
    layout_.lineHeight = 0.0f;
    // Os ids de dois menus não podem colidir (o mesmo slider "Value" no File e no
    // Edit): o id do menu entra na pilha.
    idStack_.push_back(activeMenu_);
    if (idTool_) idToolName("(popup)");
}

void Context::endPopupContent()
{
    if (popupContentDepth_ == 0) return;
    if (!idStack_.empty()) idStack_.pop_back();
    const PopupContentState& entry = popupContents_[--popupContentDepth_];
    layout_ = entry.layout;
    setPopupContentBounds(entry.clip, entry.width);
}

void Context::setPopupContentBounds(const Rect& clip, float width)
{
    popupContentClip() = clip;
    popupContentWidth() = width;
}

Rect& Context::popupContentClip()
{
    return popupContents_[popupContentDepth_ > 0 ? popupContentDepth_ - 1 : 0].clip;
}

const Rect& Context::popupContentClip() const
{
    return popupContents_[popupContentDepth_ > 0 ? popupContentDepth_ - 1 : 0].clip;
}

float& Context::popupContentWidth()
{
    return popupContents_[popupContentDepth_ > 0 ? popupContentDepth_ - 1 : 0].width;
}

float Context::popupContentWidth() const
{
    return popupContents_[popupContentDepth_ > 0 ? popupContentDepth_ - 1 : 0].width;
}

void Context::syncMenuLayoutItem(const Rect& item)
{
    if (popupContentDepth_ == 0) return;
    advanceLayout(item);
    // O menu empilha linhas encostadas (não há espaçamento entre itens), por isso o
    // cursor do layout fica exactamente onde a faixa desenhada acabou.
    layout_.cursor.y = activeMenuBounds_.y + activeMenuBounds_.height;
    layout_.cursor.x = layout_.origin.x;
}

float Context::comboHeaderWidth(StringView preview, float width, float height, unsigned flags)
{
    if ((flags & ComboFlags::NoPreview) != 0u) return height;
    if ((flags & ComboFlags::WidthFitPreview) == 0u) return width;
    float fitted = measureText(theme_.font, preview, scaledFontSize()).width + theme_.windowPadding;
    if ((flags & ComboFlags::NoArrowButton) == 0u) fitted += height * 0.2f + theme_.windowPadding;
    return larger(fitted, height);
}

void Context::drawComboHeader(DrawList& drawList, const Rect& rect, StringView preview,
        bool highlighted, const Rect& clip, unsigned flags)
{
    // O mesmo cabeçalho para a lista de strings (comboBox) e para o popup de
    // conteúdo livre (beginCombo): caixa, pré-visualização e seta.
    drawFrame(drawList, rect, highlighted ? theme_.buttonHovered : theme_.buttonBackground,
            highlighted ? theme_.inputBorderHover : theme_.buttonBorder, theme_.borderRadius, clip);
    const bool onlyArrow = (flags & ComboFlags::NoPreview) != 0u;
    const bool noArrow = !onlyArrow && (flags & ComboFlags::NoArrowButton) != 0u;
    if (!onlyArrow)
    {
        const TextMetrics metrics = measureText(theme_.font, preview, scaledFontSize());
        drawText(drawList, theme_.font, preview,
                Vec2(rect.x + theme_.windowPadding * 0.5f,
                        rect.y + (rect.height - metrics.height) * 0.5f),
                scaledFontSize(), theme_.buttonText, noArrow ? intersect(rect, clip) : clip);
    }
    if (noArrow) return;
    const float arrowSize = rect.height * 0.2f;
    const float right = onlyArrow ? rect.x + (rect.width + arrowSize) * 0.5f
                                  : rect.x + rect.width - theme_.windowPadding;
    const Vec2 arrow[] = { Vec2(right - arrowSize, rect.y + rect.height * 0.42f),
        Vec2(right, rect.y + rect.height * 0.42f),
        Vec2(right - arrowSize * 0.5f, rect.y + rect.height * 0.62f) };
    drawList.addPolygonFilled(Span<const Vec2>(arrow), theme_.buttonText, clip);
}

void Context::drawArrowGlyph(DrawList& drawList, const Rect& area, ArrowDirection direction,
        const Color& color, const Rect& clip)
{
    const float half = (area.width < area.height ? area.width : area.height) * 0.25f;
    const Vec2 centre(area.x + area.width * 0.5f, area.y + area.height * 0.5f);
    Vec2 points[3];
    switch (direction)
    {
        case ArrowDirection::Up:
            points[0] = Vec2(centre.x, centre.y - half);
            points[1] = Vec2(centre.x - half, centre.y + half);
            points[2] = Vec2(centre.x + half, centre.y + half);
            break;
        case ArrowDirection::Down:
            points[0] = Vec2(centre.x, centre.y + half);
            points[1] = Vec2(centre.x + half, centre.y - half);
            points[2] = Vec2(centre.x - half, centre.y - half);
            break;
        case ArrowDirection::Right:
            points[0] = Vec2(centre.x + half, centre.y);
            points[1] = Vec2(centre.x - half, centre.y - half);
            points[2] = Vec2(centre.x - half, centre.y + half);
            break;
        case ArrowDirection::Left:
        default:
            points[0] = Vec2(centre.x - half, centre.y);
            points[1] = Vec2(centre.x + half, centre.y + half);
            points[2] = Vec2(centre.x + half, centre.y - half);
            break;
    }
    drawList.addPolygonFilled(Span<const Vec2>(points, 3u), color, clip);
}

bool Context::arrowButton(StringView labelText, ArrowDirection direction, const Rect& bounds)
{
    WindowState* window = currentWindow();
    if (!window) return false;
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList || rect.width <= 0.0f || rect.height <= 0.0f) return false;

    const WidgetId id = makeWidgetId(labelText);
    const bool hovered = itemHovered(rect, clip, id);
    const bool clicked = itemClicked(rect, clip, id);
    const bool pressed = activeWidget_ == id;
    drawFrame(*drawList, rect,
            pressed ? theme_.buttonPressed
                    : (hovered ? theme_.buttonHovered : theme_.buttonBackground),
            hovered || pressed ? theme_.inputBorderHover : theme_.buttonBorder, theme_.borderRadius,
            clip);
    drawArrowGlyph(*drawList, rect, direction, theme_.buttonText, clip);
    if (clicked) item_.edited = true;
    return clicked;
}

bool Context::checkboxFlags(StringView labelText, unsigned& flags, unsigned flagValue,
        const Rect& bounds)
{
    if (flagValue == 0u) return false;
    bool checked = (flags & flagValue) == flagValue;
    const bool changed = checkbox(labelText, checked, bounds);
    if (!changed) return false;
    if (checked) flags |= flagValue;
    else
        flags &= ~flagValue;
    return true;
}

void Context::alignTextToFramePadding()
{
    alignTextNext_ = true;
}

float Context::textFrameOffset(const TextMetrics& metrics)
{
    if (!alignTextNext_) return 0.0f;
    alignTextNext_ = false;
    const float offset = (scaledWidgetHeight() - metrics.height) * 0.5f;
    return offset > 0.0f ? offset : 0.0f;
}

float Context::comboPopupMaxHeight(int visibleItems) const
{
    // Como o CalcMaxPopupHeightFromItemCount do ImGui: no máximo a altura de
    // visibleItems linhas, e sem máximo nenhum com zero ou menos.
    if (visibleItems <= 0) return frame_.displaySize.y;
    const float rows = static_cast<float>(visibleItems);
    const float height = (scaledWidgetHeight() + theme_.itemSpacing) * rows - theme_.itemSpacing;
    return height > 0.0f ? height : 0.0f;
}

bool Context::beginCombo(StringView labelText, StringView preview, const Rect& bounds,
        int visibleItems, unsigned flags)
{
    return beginComboImpl(labelText, preview, bounds, visibleItems, false, flags);
}

bool Context::beginCombo(StringView labelText, StringView preview, float width, int visibleItems,
        unsigned flags)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    // O avanço do cabeçalho fica para o endCombo: é lá que o layout de fora volta,
    // e avançar aqui era avançar por cima do layout de dentro do popup.
    return beginComboImpl(labelText, preview,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            visibleItems, true, flags);
}

bool Context::beginComboImpl(StringView labelText, StringView preview, const Rect& bounds,
        int visibleItems, bool advanceHeader, unsigned flags)
{
    WindowState* window = currentWindow();
    if (!window || comboContentOpen_) return false;
    const WidgetId id = makeWidgetId(labelText);
    Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList) return false;
    const float givenWidth = rect.width;
    if (flags != ComboFlags::None)
        rect.width = comboHeaderWidth(preview, givenWidth, rect.height, flags);
    const float minimumWidth =
            (flags & ComboFlags::NoPreview) != 0u ? larger(givenWidth, rect.width) : rect.width;

    comboAdvanceHeader_ = advanceHeader;
    const bool hovered = itemHovered(rect, clip, id);
    if (itemClicked(rect, clip, id)) openCombo_ = openCombo_ == id ? InvalidWidgetId : id;
    const bool open = openCombo_ == id;
    comboJustOpened_ = open && openComboFrame_ + 1u != frameNumber_;
    comboFocusArmed_ = comboJustOpened_;
    drawComboHeader(*drawList, rect, preview, hovered || open, clip, flags);
    const auto closeHeader = [&]()
    {
        comboAdvanceHeader_ = false;
        if (advanceHeader) advanceLayout(rect);
        if (float* entry = comboScrolls_.find(id)) *entry = 0.0f;
        comboFocusArmed_ = false;
        comboFocusPending_ = false;
        return false;
    };
    if (!open) return closeHeader();

    const float padding = theme_.windowPadding;
    const float maxHeight = comboPopupMaxHeight(visibleItems);
    // A caixa deste frame usa a medida do frame anterior; sem medida, uma linha.
    const bool measured = comboMeasuredId_ == id;
    const float measuredWidth = measured ? comboMeasured_.x : 0.0f;
    const float contentHeight = measured ? comboMeasured_.y : scaledWidgetHeight();
    float visibleHeight = contentHeight > maxHeight ? maxHeight : contentHeight;
    if (visibleHeight < scaledWidgetHeight()) visibleHeight = scaledWidgetHeight();
    const float maxScroll = contentHeight > visibleHeight ? contentHeight - visibleHeight : 0.0f;
    const float barWidth =
            maxScroll > 0.0f ? (theme_.scrollbarWidth > 4.0f ? theme_.scrollbarWidth * 0.35f : 4.0f)
                             : 0.0f;
    const float fittedWidth = measuredWidth + padding * 2.0f + barWidth;
    const float popupWidth = fittedWidth > minimumWidth ? fittedWidth : minimumWidth;
    const float popupHeight = visibleHeight + padding * 2.0f;
    const bool alignLeft = (flags & ComboFlags::PopupAlignLeft) != 0u;
    const float popupX =
            alignLeft ? larger(rect.right() - popupWidth, popupClipRect().x) : rect.x;
    const Rect popup(popupX, rect.y + rect.height, popupWidth, popupHeight);
    comboMinWidth_ = minimumWidth;
    comboPopupX_ = popupX;
    comboPopupWidth_ = popupWidth;
    comboAlignLeft_ = alignLeft;
    const Rect popupClip = intersect(popup, popupClipRect());
    const uint32_t left = buttonIndex(PointerButton::Left);

    float* scrollEntry = comboScrolls_.find(id);
    if (!scrollEntry)
    {
        comboScrolls_.put(id, 0.0f);
        scrollEntry = comboScrolls_.find(id);
    }
    if (!scrollEntry) return closeHeader();
    if (*scrollEntry < 0.0f) *scrollEntry = 0.0f;
    if (*scrollEntry > maxScroll) *scrollEntry = maxScroll;

    const Rect popupVisible = intersect(popup, popupClipRect());
    // O rect do popup e não o pointerOver(): enquanto é submetida, a lista é dona do ponteiro.
    if (maxScroll > 0.0f && !inputBlockedByModal() && contains(popupVisible, pointer_.position) &&
            ownWheelArea(id, popupVisible, static_cast<uint32_t>(childStack_.size()) + 1u, true) &&
            pointer_.wheelY != 0.0f)
    {
        const float rowStep = scaledWidgetHeight() + theme_.itemSpacing;
        comboFocusArmed_ = false;
        comboFocusPending_ = false;
        *scrollEntry -= pointer_.wheelY * rowStep;
        if (*scrollEntry < 0.0f) *scrollEntry = 0.0f;
        if (*scrollEntry > maxScroll) *scrollEntry = maxScroll;
        pointer_.wheelY = 0.0f;
    }
    const float scroll = *scrollEntry;
    comboScrollbarVisible_ = maxScroll > 0.0f && barWidth > 0.0f;
    comboScroll_ = scroll;
    comboMaxScroll_ = maxScroll;
    comboScrollbar_ = Rect(popup.x + popupWidth - padding - barWidth, popup.y + padding, barWidth,
            visibleHeight);
    comboScrollThumb_ = Rect();
    if (comboScrollbarVisible_)
    {
        const float fraction = visibleHeight / (visibleHeight + maxScroll);
        const float minimumThumb =
                theme_.scrollbarMinThumb < visibleHeight ? theme_.scrollbarMinThumb : visibleHeight;
        const float thumbHeight =
                visibleHeight * fraction > minimumThumb ? visibleHeight * fraction : minimumThumb;
        const float travel = visibleHeight - thumbHeight;
        const float offset = maxScroll > 0.0f ? travel * scroll / maxScroll : 0.0f;
        comboScrollThumb_ =
                Rect(comboScrollbar_.x, comboScrollbar_.y + offset, barWidth, thumbHeight);
    }
    // A caixa do frame anterior é a única medida que existe antes de o conteúdo ser submetido.
    const Rect outside(comboWasOpenAtFrameStart_ ? comboPopupBoundsAtFrameStart_ : popupClip);
    if (pointer_.pressed[left] && !contains(rect, pointer_.pressedPosition[left]) &&
            !contains(outside, pointer_.pressedPosition[left]))
    {
        openCombo_ = InvalidWidgetId;
        return closeHeader();
    }
    openComboFrame_ = frameNumber_;
    popupWindow_ = currentWindow_;
    comboBounds_ = intersect(rect, clip);
    comboPopupBounds_ = popupClip;

    comboLayout_ = layout_;
    comboContentOpen_ = true;
    comboContentId_ = id;
    comboVisibleItems_ = visibleItems;
    comboContentWindow_ = currentWindow_;
    comboHeaderRect_ = rect;
    float innerWidth = popupWidth - padding * 2.0f - barWidth;
    if (innerWidth < 1.0f) innerWidth = 1.0f;
    comboContentClip_ = intersect(
            Rect(popup.x + padding, popup.y + padding, innerWidth, visibleHeight), popupClipRect());
    comboContentWidth_ = innerWidth;
    comboItemsSubmitted_ = true;
    if (comboScrollbarVisible_)
    {
        const WidgetId scrollbarId = combineIds(id, 0x5343524f4c4cull);
        const float travel = visibleHeight - comboScrollThumb_.height;
        if (pointerPressedIn(intersect(comboScrollThumb_, popupVisible), left) &&
                activeWidget_ == InvalidWidgetId)
        {
            activeWidget_ = scrollbarId;
            focusedWidget_ = id;
        }
        if (activeWidget_ == scrollbarId)
        {
            if (pointer_.down[left] || pointer_.pressed[left] || pointer_.released[left])
            {
                comboFocusArmed_ = false;
                comboFocusPending_ = false;
                const float normalized = travel > 0.0f
                                                 ? clamp((pointer_.position.y - comboScrollbar_.y -
                                                                 comboScrollThumb_.height * 0.5f) /
                                                                   travel,
                                                           0.0f, 1.0f)
                                                 : 0.0f;
                *scrollEntry = normalized * maxScroll;
            }
            if (pointer_.released[left]) activeWidget_ = InvalidWidgetId;
        }
        comboScrollThumb_.y = comboScrollbar_.y + travel * (*scrollEntry / maxScroll);
    }
    layout_.origin = Vec2(popup.x + padding, popup.y + padding - *scrollEntry);
    layout_.cursor = layout_.origin;
    layout_.baseOriginX = layout_.origin.x;
    layout_.hasLastItem = false;
    layout_.hasExtent = false;
    layout_.contentExtent = Vec2(0.0f, 0.0f);
    layout_.fitRight = layout_.origin.x;
    layout_.nextItemWidth = 0.0f;
    layout_.lineTop = layout_.origin.y;
    layout_.lineHeight = 0.0f;
    if (scopes_) openScope(ScopeCombo, labelText);
    return true;
}

void Context::setItemDefaultFocus()
{
    if (!comboContentOpen_)
    {
        const WindowState* window = currentWindow();
        if (!window || !window->appeared || item_.disabled || item_.id == InvalidWidgetId ||
                !focusSeen_.contains(item_.id))
            return;
        focusedWidget_ = item_.id;
        textInputWidget_ = InvalidWidgetId;
        item_.focused = true;
        navVisible_ = navEnabled_;
        return;
    }
    // Só na abertura: a aplicação pede-o no item escolhido a cada frame, e aceitá-lo
    // sempre prendia a lista a esse item (ver comboFocusArmed_).
    if (!comboFocusArmed_) return;
    comboFocusPending_ = true;
    comboFocusBounds_ = item_.bounds;
}

void Context::endCombo()
{
    if (scopes_ && !closeScope(ScopeCombo)) return;
    if (!comboContentOpen_) return;
    comboContentOpen_ = false;
    comboItemsSubmitted_ = false;

    const float padding = theme_.windowPadding;
    float width = 0.0f;
    float height = 0.0f;
    if (layout_.hasExtent)
    {
        width = layout_.fitRight - layout_.baseOriginX;
        height = layout_.contentExtent.y - layout_.origin.y;
    }
    if (width < 0.0f) width = 0.0f;
    if (height < scaledWidgetHeight()) height = scaledWidgetHeight();
    comboMeasuredId_ = comboContentId_;
    comboMeasured_ = Vec2(width, height);

    WindowState* window = windows_.get(comboContentWindow_);
    if (window && window->open)
    {
        const float maxHeight = comboPopupMaxHeight(comboVisibleItems_);
        const float visibleHeight = height > maxHeight ? maxHeight : height;
        float popupWidth = larger(width + padding * 2.0f + comboScrollbar_.width, comboMinWidth_);
        float popupX = comboHeaderRect_.x;
        // Anchored on the right, the box must stay where the content was laid out.
        if (comboAlignLeft_)
        {
            popupWidth = comboPopupWidth_;
            popupX = comboPopupX_;
        }
        const Rect popup(popupX, comboHeaderRect_.y + comboHeaderRect_.height, popupWidth,
                visibleHeight + padding * 2.0f);
        DrawList& overlay = window->overlayDrawList;
        overlay.addRectFilled(popup, theme_.selectableBackground, popupClipRect());
        if (comboScrollbarVisible_)
        {
            const Rect bar(popupX + popupWidth - padding - comboScrollbar_.width,
                    popup.y + padding, comboScrollbar_.width, popup.height - padding * 2.0f);
            paintScrollbar(overlay, bar,
                    Rect(bar.x, comboScrollThumb_.y, bar.width, comboScrollThumb_.height),
                    theme_.inputBg, popupClipRect(),
                    combineIds(comboContentId_, 0x5343524f4c4cull));
        }
        comboPopupBounds_ = popup;
        comboBounds_ = comboHeaderRect_;
    }

    if (comboFocusPending_ && comboMaxScroll_ > 0.0f && comboFocusBounds_.height > 0.0f)
    {
        float* entry = comboScrolls_.find(comboContentId_);
        if (entry)
        {
            const float top = comboContentClip_.y;
            const float bottom = top + comboContentClip_.height;
            if (comboFocusBounds_.y < top) *entry -= top - comboFocusBounds_.y;
            else if (comboFocusBounds_.y + comboFocusBounds_.height > bottom)
                *entry += comboFocusBounds_.y + comboFocusBounds_.height - bottom;
            if (*entry < 0.0f) *entry = 0.0f;
            if (*entry > comboMaxScroll_) *entry = comboMaxScroll_;
            comboFocusPending_ = false;
            comboFocusArmed_ = false;
        }
    }
    const bool advanceHeader = comboAdvanceHeader_;
    layout_ = comboLayout_;
    comboAdvanceHeader_ = false;
    if (advanceHeader) advanceLayout(comboHeaderRect_);
}

StringView Context::mainMenuBarTitle()
{
    static const char kTitle[] = "##MainMenuBar";
    return StringView(kTitle, sizeof(kTitle) - 1u);
}

float Context::mainMenuBarHeight() const
{
    // A altura que o tema dá a uma barra de menu e que as barras dentro das janelas
    // já pedem (é o GetFrameHeight() do ImGui, que é a altura da barra de lá).
    return scaledMenuBarHeight();
}

bool Context::beginMainMenuBar()
{
    const float height = mainMenuBarHeight();
    if (height <= 0.0f || frame_.displaySize.x <= 0.0f) return false;
    WindowOptions options;
    options.titleBar = false;
    options.move = false;
    options.resize = false;
    options.saveSettings = false;
    options.fixedBounds = true;
    if (!beginWindow(mainMenuBarTitle(), Rect(0.0f, 0.0f, frame_.displaySize.x, height), options))
        return false;
    mainMenuBarWindow_ = currentWindow_;
    mainMenuBarOpen_ = true;
    menuBarStrip_ = height;
    WindowState* window = currentWindow();
    window->useClientArea = true;
    const Rect bar(window->bounds.x, window->bounds.y, window->bounds.width, height);
    return beginMenuBar(
            Rect(bar.x - layout_.origin.x, bar.y - layout_.origin.y, bar.width, bar.height));
}

void Context::endMainMenuBar()
{
    if (!mainMenuBarOpen_) return;
    mainMenuBarOpen_ = false;
    endMenuBar();
    endWindow();
}

namespace
{

char lowerAscii(char c)
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

bool containsIgnoringCase(StringView value, const char* term, size_t length)
{
    for (size_t start = 0u; start + length <= value.size(); ++start)
    {
        size_t i = 0u;
        while (i < length && lowerAscii(value.data()[start + i]) == lowerAscii(term[i])) ++i;
        if (i == length) return true;
    }
    return false;
}

} // namespace

bool TextFilter::passes(StringView value) const
{
    const auto blank = [](char c) { return c == ' ' || c == '\t'; };
    const char* at = text.data();
    const char* const end = at + text.size();
    bool wanted = false;
    bool found = false;
    while (at != end)
    {
        const char* stop = at;
        while (stop != end && *stop != ',') ++stop;
        const char* first = at;
        const char* last = stop;
        while (first != last && blank(*first)) ++first;
        while (first != last && blank(last[-1])) --last;
        const bool exclude = first != last && *first == '-';
        if (exclude) ++first;
        while (first != last && blank(*first)) ++first;
        if (first != last)
        {
            const bool contained =
                    containsIgnoringCase(value, first, static_cast<size_t>(last - first));
            if (exclude && contained) return false;
            if (!exclude)
            {
                wanted = true;
                found = found || contained;
            }
        }
        at = stop != end ? stop + 1 : end;
    }
    return !wanted || found;
}

bool Context::beginMenuBar(const Rect& bounds)
{
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    if (!window || !drawList) return false;
    const Rect rect = contentRect(bounds);
    if (rect.width <= 0.0f || rect.height <= 0.0f) return false;
    menuBarBounds_ = rect;
    menuBarCursorX_ = rect.x;
    menuBarActive_ = true;
    ++menuBarSerial_;
    drawList->addRectFilled(rect, theme_.menuBarBg, contentClip());
    if (scopes_) openScope(ScopeMenuBar);
    return true;
}

void Context::endMenuBar()
{
    if (scopes_ && !closeScope(ScopeMenuBar)) return;
    if (!menuBarActive_) return;
    menuBarActive_ = false;
    // A barra é um item do layout, como no ImGui - lá o BeginMenuBar abre um
    // grupo e o EndMenuBar fecha-o, e é isso que deixa o cursor abaixo da barra.
    // Sem isto o primeiro widget do conteúdo nascia debaixo da barra, e o rato em
    // cima da barra caía-lhe em cima (e vice-versa).
    advanceLayout(menuBarBounds_);
    setItemHoverRect(menuBarBounds_);
}

bool Context::beginMenu(StringView labelText, bool enabled)
{
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    const StringView text = visibleLabel(labelText);
    if (!window || !drawList || !menuBarActive_) return false;

    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    const float width = metrics.width + theme_.menuItemPadX * 2.0f;
    const Rect button(menuBarCursorX_, menuBarBounds_.y, width, menuBarBounds_.height);
    menuBarCursorX_ += width;
    const WidgetId id = combineIds(makeWidgetId(labelText), 0x4d454e55ull);
    const float popupWidth = menuWidthId_ == id ? menuPopupWidth_ : theme_.menuMinWidth;
    const Rect screen = popupClipRect();
    float popupX = button.x;
    if (popupX + popupWidth > screen.x + screen.width)
        popupX = screen.x + screen.width - popupWidth;
    if (popupX < screen.x) popupX = screen.x;
    const uint32_t left = buttonIndex(PointerButton::Left);
    const auto pressedOutside = [&](uint32_t index)
    {
        return pointer_.pressed[index] && !contains(button, pointer_.pressedPosition[index]) &&
               !contains(menuPopupBounds_, pointer_.pressedPosition[index]) &&
               !insideSubMenus(pointer_.pressedPosition[index], false);
    };
    if (openMenu_ == id && (!enabled || pressedOutside(left) ||
                                   pressedOutside(buttonIndex(PointerButton::Right))))
    {
        openMenu_ = InvalidWidgetId;
        closeSubMenus();
    }

    if (!enabled) ++disabledDepth_;
    const bool hovered = itemHovered(button, contentClip(), id) && !menuKeyboard_;
    const bool clicked = itemClicked(button, contentClip(), id);
    if (!enabled) --disabledDepth_;
    // The arrow keys skip a disabled title.
    if (enabled)
    {
        MenuBarKey barKey;
        barKey.id = id;
        barKey.bar = menuBarSerial_;
        menuBarKeys_.push_back(barKey);
    }
    if (hovered && openMenu_ != InvalidWidgetId && openMenu_ != id &&
            currentWindow_ == focusedWindow_ && !pointer_.pressed[left] && !pointer_.released[left])
    {
        openMenu_ = id;
        openContextMenu_ = InvalidWidgetId;
        closeSubMenus();
        subMenus_[0].bounds = Rect();
        menuPopupBounds_ = Rect(popupX, button.bottom(), popupWidth, 0.0f);
        focusedWidget_ = id;
    }
    if (clicked)
    {
        openMenu_ = openMenu_ == id ? InvalidWidgetId : id;
        openContextMenu_ = InvalidWidgetId;
        closeSubMenus();
        if (openMenu_ == id)
            menuPopupBounds_ = Rect(popupX, button.y + button.height, popupWidth, 0.0f);
    }
    drawList->addRectFilled(button,
            openMenu_ == id || hovered ? theme_.menuBarItemHover : theme_.menuBarBg, contentClip());
    drawText(*drawList, theme_.font, text,
            Vec2(button.x + theme_.menuItemPadX,
                    button.y + (button.height - metrics.height) * 0.5f),
            scaledFontSize(), enabled ? theme_.menuItemText : theme_.menuItemDisabled, contentClip());

    if (openMenu_ != id) return false;
    openMenuFrame_ = frameNumber_;
    popupWindow_ = currentWindow_;
    activeMenu_ = id;
    activeMenuBounds_ = menuPopupBounds_;
    activeMenuBounds_.x = popupX;
    activeMenuBounds_.y = button.y + button.height;
    activeMenuBounds_.width = popupWidth;
    activeMenuBounds_.height = 0.0f;
    beginPopupContent(activeMenuBounds_);
    if (scopes_) openScope(ScopeMenu, labelText);
    return true;
}

void Context::endMenu()
{
    if (scopes_ && !closeScope(ScopeMenu)) return;
    if (activeMenu_ == InvalidWidgetId) return;
    if (popupContentDepth_ > 0 && layout_.hasLastItem)
    {
        const float contentBottom = layout_.lastItem.y + layout_.lastItem.height;
        const float minimum = activeMenuBounds_.y + activeMenuBounds_.height;
        if (contentBottom > minimum) activeMenuBounds_.height = contentBottom - activeMenuBounds_.y;
    }
    WindowState* window = currentWindow();
    if (window && activeMenuBounds_.height > 0.0f)
    {
        const Rect clip = popupClipRect();
        window->overlayDrawList.addRect(activeMenuBounds_, theme_.menuBorder, clip);
        menuPopupBounds_ = activeMenuBounds_;
        if (menuMeasuredWidth_ > 0.0f)
        {
            menuWidthId_ = activeMenu_;
            menuPopupWidth_ = menuMeasuredWidth_ > theme_.menuMinWidth ? menuMeasuredWidth_
                                                                       : theme_.menuMinWidth;
        }
    }
    if (popupContentDepth_ > 0 && layout_.hasExtent)
    {
        const float contentRight = layout_.contentExtent.x - layout_.baseOriginX;
        if (contentRight > menuMeasuredWidth_) menuMeasuredWidth_ = contentRight;
    }
    endPopupContent();
    menuMeasuredWidth_ = 0.0f;
    activeMenu_ = InvalidWidgetId;
}

bool Context::menuItemInternal(StringView labelText, bool enabled, bool* checked,
        StringView shortcut)
{
    const bool insideMenu = activeMenu_ != InvalidWidgetId;
    WindowState* window = currentWindow();
    if (!window || (!insideMenu && popupContentDepth_ == 0)) return false;
    DrawList* active = insideMenu ? &window->overlayDrawList : currentDrawList();
    if (!active) return false;
    DrawList& popup = *active;
    const Rect clip = insideMenu ? popupClipRect() : popupContentClip();
    Rect item;
    if (insideMenu)
    {
        const float itemTop = popupContentDepth_ > 0
                                      ? layout_.cursor.y
                                      : activeMenuBounds_.y + activeMenuBounds_.height;
        item = Rect(activeMenuBounds_.x, itemTop, activeMenuBounds_.width, scaledMenuItemHeight());
        activeMenuBounds_.height = item.y + item.height - activeMenuBounds_.y;
        syncMenuLayoutItem(item);
    }
    else
    {
        item = Rect(layout_.origin.x, layout_.cursor.y, popupContentWidth(), scaledMenuItemHeight());
        advanceLayout(item);
    }
    const WidgetId id = insideMenu
                                ? combineIds(activeMenu_,
                                          static_cast<WidgetId>(activeMenuBounds_.height * 100.0f))
                                : combineIds(idStack_.empty() ? InvalidWidgetId : idStack_.back(),
                                          makeWidgetId(labelText));
    if (!enabled) ++disabledDepth_;
    const bool pointed = itemHovered(item, clip, id);
    const bool clicked = itemClicked(item, clip, id);
    if (!enabled) --disabledDepth_;
    const bool hovered = menuItemLit(id, pointed, enabled, false);
    popup.addRectFilled(item, hovered ? theme_.menuItemHover : theme_.menuBg, clip);
    const TextMetrics metrics = measureText(theme_.font, visibleLabel(labelText), scaledFontSize());
    const TextMetrics shortcutMetrics =
            shortcut.size() > 0u ? measureText(theme_.font, shortcut, scaledFontSize())
                                 : TextMetrics();
    const float checkWidth = checked ? scaledMenuItemHeight() : 0.0f;
    const float shortcutWidth =
            shortcut.size() > 0u ? shortcutMetrics.width + theme_.menuItemPadX * 2.0f : 0.0f;
    const float itemWidth = metrics.width + theme_.menuItemPadX * 2.0f + checkWidth + shortcutWidth;
    if (insideMenu)
    {
        if (subMenuDepth_ == 0)
        {
            if (itemWidth > menuMeasuredWidth_) menuMeasuredWidth_ = itemWidth;
        }
        else if (itemWidth > subMenus_[subMenuDepth_ - 1].measured)
        {
            subMenus_[subMenuDepth_ - 1].measured = itemWidth;
        }
    }
    if (checked && *checked)
    {
        const float checkSize = scaledMenuItemHeight() * 0.38f;
        const float checkX =
                item.x + theme_.menuItemPadX + (scaledMenuItemHeight() - checkSize) * 0.5f;
        const float checkY = item.y + (item.height - checkSize) * 0.5f;
        popup.addLine(Vec2(checkX, checkY + checkSize * 0.50f),
                Vec2(checkX + checkSize * 0.35f, checkY + checkSize), theme_.menuCheckMark, clip,
                2.0f);
        popup.addLine(Vec2(checkX + checkSize * 0.35f, checkY + checkSize),
                Vec2(checkX + checkSize, checkY), theme_.menuCheckMark, clip, 2.0f);
    }
    drawText(popup, theme_.font, visibleLabel(labelText),
            Vec2(item.x + theme_.menuItemPadX + checkWidth,
                    item.y + (item.height - metrics.height) * 0.5f),
            scaledFontSize(),
            enabled ? (hovered ? theme_.menuItemTextHover : theme_.menuItemText)
                    : theme_.menuItemDisabled,
            clip);
    if (shortcut.size() > 0u)
    {
        drawText(popup, theme_.font, shortcut,
                Vec2(item.x + item.width - theme_.menuItemPadX - shortcutMetrics.width,
                        item.y + (item.height - shortcutMetrics.height) * 0.5f),
                scaledFontSize(), theme_.menuItemDisabled, clip);
    }
    if (clicked)
    {
        if (checked) *checked = !*checked;
        if ((itemFlagBits_ & ItemFlags::KeepMenuOpen) == 0u)
        {
            openMenu_ = InvalidWidgetId;
            openContextMenu_ = InvalidWidgetId;
            closeSubMenus();
        }
    }
    return clicked;
}

bool Context::menuItem(StringView labelText, bool enabled)
{
    return menuItemInternal(labelText, enabled, nullptr);
}

bool Context::menuItem(StringView labelText, StringView shortcut, bool enabled, bool selected)
{
    bool marked = selected;
    // O `selected` é do item (desenha a marca), o retorno é o clique: um item que
    // faz de caixa de escolha passa o valor por referência a esta variável.
    return menuItemInternal(labelText, enabled, selected ? &marked : nullptr, shortcut);
}

bool Context::menuCheckbox(StringView labelText, bool& checked, bool enabled)
{
    return menuItemInternal(labelText, enabled, &checked);
}

bool Context::beginSubMenu(StringView labelText, bool enabled)
{
    const bool insideMenu = activeMenu_ != InvalidWidgetId;
    WindowState* window = currentWindow();
    if (!window || (!insideMenu && popupContentDepth_ == 0) || subMenuDepth_ >= kSubMenuLevels)
        return false;
    const int depth = subMenuDepth_;
    SubMenuLevel& level = subMenus_[depth];
    DrawList* active = insideMenu ? &window->overlayDrawList : currentDrawList();
    if (!active) return false;
    DrawList& popup = *active;
    const Rect clip = insideMenu ? popupClipRect() : popupContentClip();
    Rect item;
    if (insideMenu)
    {
        const float itemTop = popupContentDepth_ > 0
                                      ? layout_.cursor.y
                                      : activeMenuBounds_.y + activeMenuBounds_.height;
        item = Rect(activeMenuBounds_.x, itemTop, activeMenuBounds_.width, scaledMenuItemHeight());
        activeMenuBounds_.height = item.y + item.height - activeMenuBounds_.y;
        syncMenuLayoutItem(item);
    }
    else
    {
        item = Rect(layout_.origin.x, layout_.cursor.y, popupContentWidth(), scaledMenuItemHeight());
        advanceLayout(item);
    }
    const WidgetId id = insideMenu
                                ? combineIds(activeMenu_,
                                          combineIds(makeWidgetId(labelText), 0x5355424d454e55ull))
                                : combineIds(idStack_.empty() ? InvalidWidgetId : idStack_.back(),
                                          combineIds(makeWidgetId(labelText), 0x5355424d454e55ull));
    const bool pointed = enabled && itemHovered(item, clip, id);
    const bool clicked = enabled && itemClicked(item, clip, id);
    const bool hovered = menuItemLit(id, pointed, enabled, true);
    const bool keyed = menuKeyOpen_ == id || (clicked && enterPressed_);
    if (keyed)
    {
        menuKeyOpen_ = InvalidWidgetId;
        menuKeyboard_ = true;
        menuKeyEnter_ = depth + 1;
    }
    const Rect parent = depth > 0    ? subMenus_[depth - 1].boundsAtFrameStart
                        : insideMenu ? menuPopupBounds_
                                     : popupContentClip();
    const bool overParent = !menuKeyboard_ && contains(parent, pointer_.position) &&
                            !insideSubMenus(pointer_.position, true, depth);
    const bool towardChild = level.open != InvalidWidgetId && overParent &&
                             movingTowardSubMenu(parent, level.bounds);
    if (level.open == id && !hovered && !clicked && overParent && !towardChild &&
            activeWidget_ == InvalidWidgetId)
        closeSubMenus(depth);
    if (enabled && ((hovered && !menuKeyboard_ && !towardChild) || clicked || keyed))
    {
        if (level.open != id) closeSubMenus(depth);
        level.open = id;
        const float popupWidth = level.widthId == id ? level.width : theme_.menuMinWidth;
        const Rect place = popupClipRect();
        float popupX = item.x + item.width;
        const float clipRight = place.x + place.width;
        if (popupX + popupWidth > clipRight)
        {
            const float leftPopupX = item.x - popupWidth;
            popupX = leftPopupX >= place.x ? leftPopupX : clipRight - popupWidth;
        }
        if (popupX < place.x) popupX = place.x;
        level.bounds = Rect(popupX, item.y, popupWidth, 0.0f);
    }
    popup.addRectFilled(item, level.open == id || hovered ? theme_.menuItemHover : theme_.menuBg,
            clip);
    const TextMetrics metrics = measureText(theme_.font, visibleLabel(labelText), scaledFontSize());
    drawText(popup, theme_.font, visibleLabel(labelText),
            Vec2(item.x + theme_.menuItemPadX, item.y + (item.height - metrics.height) * 0.5f),
            scaledFontSize(), enabled ? theme_.menuItemText : theme_.menuItemDisabled, clip);
    const float arrowSize = item.height * 0.18f;
    const float arrowX = item.x + item.width - theme_.menuItemPadX - arrowSize;
    const float arrowY = item.y + item.height * 0.5f;
    const Vec2 arrow[] = { Vec2(arrowX, arrowY - arrowSize), Vec2(arrowX, arrowY + arrowSize),
        Vec2(arrowX + arrowSize, arrowY) };
    popup.addPolygonFilled(Span<const Vec2>(arrow), theme_.menuSubmenuArrow, clip);
    if (level.open != id) return false;

    level.frame = frameNumber_;
    level.restoreMenu = activeMenu_;
    level.parentBounds = activeMenuBounds_;
    level.measured = 0.0f;
    ++subMenuDepth_;
    activeMenu_ = id;
    activeMenuBounds_ = level.bounds;
    activeMenuBounds_.height = 0.0f;
    beginPopupContent(activeMenuBounds_);
    if (scopes_) openScope(ScopeSubMenu, labelText);
    return true;
}

void Context::endSubMenu()
{
    if (scopes_ && !closeScope(ScopeSubMenu)) return;
    if (subMenuDepth_ == 0) return;
    SubMenuLevel& level = subMenus_[subMenuDepth_ - 1];
    if (popupContentDepth_ > 0 && layout_.hasLastItem)
    {
        const float contentBottom = layout_.lastItem.y + layout_.lastItem.height;
        const float minimum = activeMenuBounds_.y + activeMenuBounds_.height;
        if (contentBottom > minimum) activeMenuBounds_.height = contentBottom - activeMenuBounds_.y;
    }
    WindowState* window = currentWindow();
    if (window && activeMenuBounds_.height > 0.0f)
    {
        window->overlayDrawList.addRect(activeMenuBounds_, theme_.menuBorder, popupClipRect());
        level.bounds = activeMenuBounds_;
        if (level.measured > 0.0f)
        {
            level.widthId = activeMenu_;
            level.width = larger(level.measured, theme_.menuMinWidth);
        }
    }
    endPopupContent();
    activeMenu_ = level.restoreMenu;
    activeMenuBounds_ = level.parentBounds;
    --subMenuDepth_;
}

void Context::closeSubMenus(int level)
{
    for (int i = level; i < kSubMenuLevels; ++i) subMenus_[i].open = InvalidWidgetId;
}

bool Context::insideSubMenus(const Vec2& point, bool atFrameStart, int level) const
{
    for (int i = level; i < kSubMenuLevels; ++i)
        if (contains(atFrameStart ? subMenus_[i].boundsAtFrameStart : subMenus_[i].bounds, point))
            return true;
    return false;
}

bool Context::menuItemLit(WidgetId id, bool hovered, bool enabled, bool subMenu)
{
    if (enabled)
    {
        MenuKeyItem item;
        item.id = id;
        item.layer = popupContentIndex_ + 1;
        item.level = subMenuDepth_;
        item.subMenu = subMenu;
        menuKeys_.push_back(item);
        if (menuKeyEnter_ == subMenuDepth_)
        {
            focusedWidget_ = id;
            menuKeyEnter_ = -1;
        }
    }
    return menuKeyboard_ ? enabled && focusedWidget_ == id : hovered;
}

void Context::navigateMenus()
{
    if (menuKeys_.empty() || wantsTextInput_ || navKeysUsed_ ||
            activeWidget_ != InvalidWidgetId ||
            !(upPressed_ || downPressed_ || leftPressed_ || rightPressed_) ||
            (navEnabled_ && !menuWasOpenAtFrameStart_))
        return;
    int layer = 0;
    for (const MenuKeyItem& item: menuKeys_) layer = item.layer > layer ? item.layer : layer;
    int current = -1;
    int level = 0;
    const int count = static_cast<int>(menuKeys_.size());
    for (int i = 0; i < count; ++i)
        if (menuKeys_[i].id == focusedWidget_ && menuKeys_[i].layer == layer)
        {
            current = i;
            level = menuKeys_[i].level;
        }
    // An item left from before the keys took over does not count.
    if (!menuKeyboard_ && current >= 0 && menuKeys_[current].level == 0) current = -1;
    const bool inBar = openMenu_ != InvalidWidgetId;
    menuKeyboard_ = true;
    navKeysUsed_ = true;
    if (upPressed_ || downPressed_)
    {
        const int step = downPressed_ ? 1 : -1;
        int at = current >= 0 ? current : (downPressed_ ? count - 1 : 0);
        for (int i = 0; i < count; ++i)
        {
            at = (at + step + count) % count;
            if (menuKeys_[at].layer == layer && menuKeys_[at].level == level) break;
        }
        if (menuKeys_[at].layer != layer || menuKeys_[at].level != level) return;
        focusedWidget_ = menuKeys_[at].id;
        textInputWidget_ = InvalidWidgetId;
        closeSubMenus(level);
        return;
    }
    if (rightPressed_ && current >= 0 && menuKeys_[current].subMenu)
    {
        menuKeyOpen_ = menuKeys_[current].id;
        return;
    }
    if (leftPressed_ && level > 0)
    {
        focusedWidget_ = subMenus_[level - 1].open;
        closeSubMenus(level - 1);
        return;
    }
    if (!inBar) return;
    // The neighbour on the same bar, round the ends.
    const int bars = static_cast<int>(menuBarKeys_.size());
    int open = -1;
    for (int i = 0; i < bars; ++i)
        if (menuBarKeys_[i].id == openMenu_) open = i;
    if (open < 0) return;
    int next = open;
    do next = (next + (rightPressed_ ? 1 : -1) + bars) % bars;
    while (menuBarKeys_[next].bar != menuBarKeys_[open].bar);
    if (next == open) return;
    openMenu_ = menuBarKeys_[next].id;
    focusedWidget_ = openMenu_;
    closeSubMenus();
    menuKeyEnter_ = 0;
}

void Context::menuSeparator()
{
    const bool insideMenu = activeMenu_ != InvalidWidgetId;
    WindowState* window = currentWindow();
    if (!window || (!insideMenu && popupContentDepth_ == 0)) return;
    DrawList* active = insideMenu ? &window->overlayDrawList : currentDrawList();
    if (!active) return;
    const Rect clip = insideMenu ? popupClipRect() : popupContentClip();
    Rect separator;
    if (insideMenu)
    {
        const float separatorTop = popupContentDepth_ > 0
                                           ? layout_.cursor.y
                                           : activeMenuBounds_.y + activeMenuBounds_.height;
        separator = Rect(activeMenuBounds_.x, separatorTop, activeMenuBounds_.width,
                theme_.itemSpacing);
        activeMenuBounds_.height = separator.y + separator.height - activeMenuBounds_.y;
        // O separador também anda no layout: o que vier a seguir cai por baixo dele.
        if (popupContentDepth_ > 0)
        {
            layout_.cursor.y = activeMenuBounds_.y + activeMenuBounds_.height;
            layout_.cursor.x = layout_.origin.x;
            layout_.lineTop = layout_.cursor.y;
            layout_.lineHeight = 0.0f;
        }
    }
    else
    {
        separator =
                Rect(layout_.origin.x, layout_.cursor.y, popupContentWidth(), theme_.itemSpacing);
        advanceLayout(separator);
    }
    active->addRectFilled(separator, theme_.menuBg, clip);
    active->addRectFilled(Rect(separator.x + theme_.menuItemPadX,
                                  separator.y + separator.height * 0.5f,
                                  separator.width - theme_.menuItemPadX * 2.0f, 1.0f),
            theme_.menuSeparator, clip);
}

bool Context::beginContextMenu(StringView idText, const Rect& bounds, unsigned flags)
{
    WindowState* window = currentWindow();
    if (!window) return false;
    return contextMenu(combineIds(makeWidgetId(idText), 0x434f4e54455854ull), contentRect(bounds),
            true, false, contextMenuButton(flags));
}

bool Context::beginItemContextMenu(StringView idText, unsigned flags)
{
    if (!currentWindow()) return false;
    const WidgetId id = idText.empty() ? item_.id : makeWidgetId(idText);
    if (id == InvalidWidgetId) return false;
    return contextMenu(combineIds(id, 0x4954454d435458ull), item_.bounds, true, true,
            contextMenuButton(flags));
}

bool Context::beginWindowContextMenu(StringView idText, bool overItems, unsigned flags)
{
    if (!currentWindow()) return false;
    // A menu submitted this frame and still open belongs to an item, or has the press inside it.
    const bool taken = openContextMenu_ != InvalidWidgetId && openMenuFrame_ == frameNumber_;
    return contextMenu(combineIds(makeWidgetId(idText), 0x57494e435458ull), contentClip(),
            !taken && (overItems || (!menuWasOpenAtFrameStart_ && !isAnyItemHovered())), true,
            contextMenuButton(flags));
}

PointerButton Context::contextMenuButton(unsigned flags)
{
    if ((flags & PopupFlags::MouseButtonLeft) != 0u) return PointerButton::Left;
    if ((flags & PopupFlags::MouseButtonMiddle) != 0u) return PointerButton::Middle;
    return PointerButton::Right;
}

bool Context::beginVoidContextMenu(StringView idText, unsigned flags)
{
    if (!enabled_ || currentWindow()) return false;
    const WidgetId id = combineIds(hashText(idText), 0x564f4944435458ull);
    const PointerButton button = contextMenuButton(flags);
    const uint32_t index = buttonIndex(button);
    const Vec2& position = pointer_.pressedPosition[index];
    bool wantsOpen = pointer_.pressed[index] && !inputBlockedByModal() &&
                     modalWindowId_ == InvalidWidgetId && !modalPopupWasOpenAtFrameStart_ &&
                     disabledDepth_ == 0u && !topWindowAt(position) &&
                     !contains(menuBarBounds_, position);
    if (wantsOpen && menuWasOpenAtFrameStart_)
    {
        wantsOpen = !comboWasOpenAtFrameStart_ && !dockTabListWasOpenAtFrameStart_ &&
                    !contains(menuPopupBoundsAtFrameStart_, position) && !insideSubMenus(position);
        for (int i = 0; i < popupDepth_; ++i)
            if (popups_[i].wasOpenAtFrameStart) wantsOpen = false;
    }
    else if (wantsOpen)
        wantsOpen = !pointerBlockedByOpenPopup(position);
    if (!wantsOpen && openContextMenu_ != id) return false;

    // The menu needs a window to be drawn in: one that is nothing else.
    WindowOptions options;
    options.titleBar = false;
    options.move = false;
    options.resize = false;
    options.saveSettings = false;
    options.scroll = false;
    options.inputs = false;
    options.navigation = false;
    options.fixedBounds = true;
    options.raiseOnFocus = false;
    options.backgroundAlpha = 0.0f;
    if (!beginWindow("##igui.voidmenu", Rect(0.0f, 0.0f, 1.0f, 1.0f), options)) return false;
    currentWindow()->drawList.clearCommands();
    voidMenuWindow_ = currentWindow_;
    if (!contextMenu(id, Rect(), true, false, button, wantsOpen))
    {
        endWindow();
        return false;
    }
    voidMenuOpen_ = true;
    return true;
}

// A press outside an open menu, with nothing else open: it closes that menu and may open another.
bool Context::pressedPastMenu(const Rect& visible, uint32_t button) const
{
    if (!pointer_.pressed[button] || inputBlockedByModal() || !menuWasOpenAtFrameStart_) return false;
    if (comboWasOpenAtFrameStart_ || dockTabListWasOpenAtFrameStart_) return false;
    for (int i = 0; i < popupDepth_; ++i)
        if (popups_[i].wasOpenAtFrameStart) return false;
    const Vec2& position = pointer_.pressedPosition[button];
    return contains(visible, position) && currentWindow_ != WindowHandle() &&
           currentWindow_ == topWindowAt(position) && !contains(menuBarBounds_, position) &&
           !contains(menuPopupBoundsAtFrameStart_, position) && !insideSubMenus(position);
}

// target in absolute coordinates; canOpen false only keeps a menu already open; pastMenus also
// opens on the press that closes another menu.
bool Context::contextMenu(WidgetId id, const Rect& target, bool canOpen, bool pastMenus,
        PointerButton button, bool forceOpen)
{
    const float popupWidth = menuWidthId_ == id ? menuPopupWidth_ : theme_.menuMinWidth;
    const Rect visible = intersect(target, contentClip());
    const uint32_t opener = buttonIndex(button);
    const uint32_t right = buttonIndex(PointerButton::Right);
    const uint32_t left = buttonIndex(PointerButton::Left);
    const bool openedNow = forceOpen ||
                           (canOpen && (pointerPressedIn(visible, opener) ||
                                               (pastMenus && pressedPastMenu(visible, opener))));
    if (openedNow)
    {
        openContextMenu_ = id;
        openMenu_ = InvalidWidgetId;
        closeSubMenus();
        contextMenuAnchor_ = pointer_.pressedPosition[opener];
        menuPopupBounds_ = Rect(contextMenuAnchor_.x, contextMenuAnchor_.y, popupWidth, 0.0f);
    }
    if (openContextMenu_ != id) return false;
    const auto pressedOutside = [&](uint32_t index)
    {
        return pointer_.pressed[index] &&
               !contains(menuPopupBounds_, pointer_.pressedPosition[index]) &&
               !insideSubMenus(pointer_.pressedPosition[index], false);
    };
    if (!openedNow && (pressedOutside(left) || pressedOutside(right) || pressedOutside(opener)))
    {
        openContextMenu_ = InvalidWidgetId;
        closeSubMenus();
        return false;
    }
    openMenuFrame_ = frameNumber_;
    popupWindow_ = currentWindow_;
    activeMenu_ = id;
    const Rect screen = popupClipRect();
    const float popupHeight = menuPopupBounds_.height;
    float popupX = contextMenuAnchor_.x;
    if (popupX + popupWidth > screen.x + screen.width)
        popupX = contextMenuAnchor_.x - popupWidth >= screen.x
                         ? contextMenuAnchor_.x - popupWidth
                         : screen.x + screen.width - popupWidth;
    if (popupX < screen.x) popupX = screen.x;
    float popupY = contextMenuAnchor_.y;
    if (popupY + popupHeight > screen.y + screen.height)
        popupY = contextMenuAnchor_.y - popupHeight >= screen.y
                         ? contextMenuAnchor_.y - popupHeight
                         : screen.y + screen.height - popupHeight;
    if (popupY < screen.y) popupY = screen.y;
    activeMenuBounds_ = Rect(popupX, popupY, popupWidth, 0.0f);
    beginPopupContent(activeMenuBounds_);
    if (scopes_) openScope(ScopeMenu);
    return true;
}

void Context::endContextMenu()
{
    endMenu();
    if (voidMenuOpen_ && currentWindow_ == voidMenuWindow_)
    {
        voidMenuOpen_ = false;
        endWindow();
    }
}

// ── O slider e o drag, um só caminho para todos os tipos ─────────────────────
// O slider (a pista) e o drag (a caixa) são um só caminho em double, com o tipo
// a decidir três coisas: se o valor é inteiro (arredonda a cada mexida), como se
// escreve e como se lê (o formato do chamador) e o que fica no fim (o float, o
// int, o que a família escalar apontar). O ImGui faz o mesmo com os templates
// dele - com o FLOATTYPE a ser double nos tipos de 64 bits -, e é o que faz o
// "%04X", o "%.10f grams" e os s8..u64 valerem em todas as widgets numéricas.
bool Context::sliderCore(StringView labelText, double& value, double minimum, double maximum,
        const NumericKind& kind, const Rect& bounds, unsigned flags, const char* format)
{
    const bool integer = kind.integer;
    WindowState* window = currentWindow();
    if (!window) return false;
    // Um intervalo dado ao contrário (o "slider s32 reverse" do demo) fica com o
    // mínimo dado à esquerda; os limites para limitar o valor são os ordenados. Um
    // intervalo vazio desenha-se na mesma, com o valor preso a ele.
    const double low = minimum < maximum ? minimum : maximum;
    const double high = minimum < maximum ? maximum : minimum;

    const WidgetId id = makeWidgetId(labelText);
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList) return false;
    // Sem formato do chamador, o valor sai no formato de sempre do
    // formatNumericValue: o inteiro inteiro e o real com até três casas, sem
    // expoente (um "%g" escrevia "1.23e+03", e o editor abria com isso).
    const char* valueFormat = format;
    const StringView text = visibleLabel(labelText);
    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    const float labelWidth = metrics.width + theme_.windowPadding;
    const float usableWidth = rect.width > labelWidth ? rect.width - labelWidth : 0.0f;
    float valueWidth = usableWidth * 0.28f;
    if (valueWidth < 56.0f) valueWidth = 56.0f;
    if (valueWidth > 84.0f) valueWidth = 84.0f;
    const bool wantsValueEditor = (flags & SliderFlags::NoInput) == 0u;
    const float requestedTrackWidth = usableWidth - (wantsValueEditor ? valueWidth : 0.0f) -
                                      (wantsValueEditor ? theme_.itemSpacing : 0.0f);
    const float trackWidth = requestedTrackWidth > 28.0f ? requestedTrackWidth : usableWidth;
    const bool hasValueEditor = wantsValueEditor && requestedTrackWidth > 28.0f;
    const Rect track(rect.x + labelWidth, rect.y + rect.height * 0.4f, trackWidth,
            rect.height * 0.2f);
    const Rect grab(track.x, rect.y, track.width, rect.height);
    // The handle's centre stops this far in from each end of the track, so the
    // whole handle and a small gap fit; a track too short for it uses its length.
    const float handleRadius = rect.height * 0.28f;
    const float handleInset =
            track.width > (handleRadius + 2.0f) * 2.0f ? handleRadius + 2.0f : 0.0f;
    // O item é a track: é este itemHovered que identifica o slider (o
    // sliderValue só faz o teste do ponteiro) e é ele que dá o realce.
    const WidgetId trackId = combineIds(id, 0x534c49444552ull);
    const bool trackHovered = itemHovered(grab, clip, trackId);
    double dragged = clampDouble(value, low, high);
    const bool singlePrecision = kind.singlePrecision;
    const bool sliderChanged = sliderValue(grab, clip, trackId, dragged, minimum, maximum, false,
            flags, integer, singlePrecision, handleInset, format);
    // O editor de valor que o slider desenha à parte não pode ser o item que
    // isItemHovered devolve (ver keepItemStatus).
    const ItemStatus trackStatus = item_;
    bool changed = false;
    if (sliderChanged)
        changed = setScalarValue(value, dragged, low, high, integer, true, singlePrecision);
    const bool visible = logOut_ || !outOfView(rect, clip);
    const double normalized =
            minimum == maximum || !visible
                    ? 0.0
                    : clampDouble(sliderNormDouble(clampDouble(value, low, high), minimum, maximum,
                                          sliderLogarithmic(static_cast<float>(minimum),
                                                  static_cast<float>(maximum), flags)),
                              0.0, 1.0);
    const float handleX = track.x + handleInset +
                          (track.width - handleInset * 2.0f) * static_cast<float>(normalized);
    if (visible)
    {
        drawText(*drawList, theme_.font, text,
                Vec2(rect.x, rect.y + (rect.height - metrics.height) * 0.5f), scaledFontSize(),
                theme_.labelText, clip);
        const float trackRadius = track.height * 0.5f;
        drawList->addRectFilledRounded(track, trackRadius,
                trackHovered ? theme_.sliderTrackHover : theme_.sliderBackground, clip);
        drawList->addRectFilledRounded(Rect(track.x, track.y, handleX - track.x, track.height),
                trackRadius, trackHovered ? theme_.sliderFillHover : theme_.sliderFilled, clip);
        drawList->addCircleFilled(Vec2(handleX, track.y + track.height * 0.5f), handleRadius,
                activeWidget_ == trackId
                        ? theme_.sliderThumbPressed
                        : (trackHovered ? theme_.sliderThumbHover : theme_.sliderHandle),
                clip);
    }

    bool textChanged = false;
    if (hasValueEditor)
    {
        const Rect valueRect(track.x + track.width + theme_.itemSpacing, rect.y, valueWidth,
                rect.height);
        pushId(id);
        double field = value;
        textChanged = numericField("value", field, kind,
                Rect(valueRect.x - layout_.origin.x, valueRect.y - layout_.origin.y,
                        valueRect.width, valueRect.height),
                valueFormat);
        popId();
        if (textChanged)
            changed = setScalarValue(value, field, low, high, integer,
                              (flags & SliderFlags::AllowOutOfRange) == 0u, singlePrecision) ||
                      changed;
    }
    keepItemStatus(trackStatus, rect);
    return changed;
}

// Põe um valor que veio do ponteiro ou do campo de texto: arredonda quando o tipo
// é inteiro e limita ao intervalo quando lhe dizem para limitar (o slider limita
// sempre; o campo de texto só quando o AllowOutOfRange não está posto).
bool Context::setScalarValue(double& value, double next, double minimum, double maximum,
        bool integer, bool clampToRange, bool singlePrecision)
{
    if (integer)
    {
        // Um tipo inteiro arredonda a cada mexida - no double, com o floor, para
        // não estourar num valor grande (um u64 não cabe num long long, mas cabe
        // neste double).
        const double rounded = next < 0.0 ? -floor(-next + 0.5) : floor(next + 0.5);
        const double limited = clampToRange ? clampDouble(rounded, minimum, maximum) : rounded;
        const bool changed = limited != value;
        value = limited;
        return changed;
    }
    double limited = clampToRange ? clampDouble(next, minimum, maximum) : next;
    if (singlePrecision) limited = roundedToFloat(limited);
    const bool changed = limited != value;
    value = limited;
    return changed;
}

bool Context::sliderFloat(StringView labelText, float& value, float minimum, float maximum,
        const Rect& bounds, unsigned flags, const char* format)
{
    double working = static_cast<double>(value);
    const bool changed = sliderCore(labelText, working, static_cast<double>(minimum),
            static_cast<double>(maximum), realKind(true), bounds, flags, format);
    value = static_cast<float>(working);
    return changed;
}

bool Context::sliderInt(StringView labelText, int& value, int minimum, int maximum,
        const Rect& bounds, unsigned flags, const char* format)
{
    double working = static_cast<double>(value);
    sliderCore(labelText, working, static_cast<double>(minimum), static_cast<double>(maximum),
            intKind(), bounds, flags, format);
    const double limited =
            clampDouble(working, static_cast<double>(INT_MIN), static_cast<double>(INT_MAX));
    const int result = static_cast<int>(limited);
    if (result == value) return false;
    value = result;
    item_.edited = true;
    return true;
}

// O SliderAngle do ImGui: o valor é em radianos, o intervalo e o texto são em
// graus (é o que faz um ângulo ser legível), e a conversão é o que a widget é.
bool Context::sliderAngle(StringView labelText, float& radians, float degreesMinimum,
        float degreesMaximum, const Rect& bounds, unsigned flags, const char* format)
{
    const float degrees = radians * 180.0f / GizmoPi;
    float edited = degrees;
    const bool changed = sliderFloat(labelText, edited, degreesMinimum, degreesMaximum, bounds,
            flags, format ? format : "%.0f deg");
    if (changed) radians = edited * GizmoPi / 180.0f;
    return changed;
}

// O VSlider do ImGui: uma faixa vertical onde o valor cresce para cima, com uma
// barra cheia a partir de baixo, o valor escrito no topo e o rótulo ao lado. O
// fader é outra coisa (um controle de mistura com cap rígido); este é o slider
// de sempre, só que de pé.
bool Context::vSliderImpl(StringView labelText, float& value, float minimum, float maximum,
        const Rect& bounds, int precision, unsigned flags, const char* format)
{
    WindowState* window = currentWindow();
    if (!window) return false;

    const WidgetId id = makeWidgetId(labelText);
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList || rect.width <= 0.0f || rect.height <= 0.0f) return false;

    const StringView text = visibleLabel(labelText);
    const bool hovered = itemHovered(rect, clip, id);
    double dragged = static_cast<double>(value);
    const bool changed = sliderValue(rect, clip, id, dragged, static_cast<double>(minimum),
            static_cast<double>(maximum), true, flags, false, true, 0.0f, format);
    value = static_cast<float>(dragged);
    // O item é a faixa: o texto do valor e o rótulo são desenho, não sub-itens.
    const ItemStatus trackStatus = item_;
    float normalized =
            minimum == maximum ? 0.0f : clamp((value - minimum) / (maximum - minimum), 0.0f, 1.0f);
    if (sliderLogarithmic(minimum, maximum, flags))
        normalized = clamp(static_cast<float>(sliderNormDouble(clamp(value, minimum, maximum),
                                   minimum, maximum, true)),
                0.0f, 1.0f);

    char number[64];
    if (format)
    {
        const bool integer = precision < 0;
        const double shown = static_cast<double>(value);
        formatNumericValue(number, static_cast<int>(sizeof(number)),
                integer ? floor(shown + 0.5) : shown, integer, format, integer ? 32 : 0, true);
    }
    else if (precision < 0) snprintf(number, sizeof(number), "%.0f", static_cast<double>(value));
    else
        snprintf(number, sizeof(number), "%.*f", precision, static_cast<double>(value));
    const StringView numberText(number);

    drawList->addRectFilledRounded(rect, theme_.borderRadius,
            hovered ? theme_.inputBgHover : theme_.inputBg, clip);
    const float grabHeight = rect.height * normalized;
    if (grabHeight > 0.0f)
    {
        drawList->addRectFilledRounded(
                Rect(rect.x, rect.y + rect.height - grabHeight, rect.width, grabHeight),
                theme_.borderRadius,
                activeWidget_ == id ? theme_.sliderThumbPressed : theme_.sliderFilled, clip);
    }
    // O valor fica no topo da faixa, centrado e escrito por cima do grab que lá
    // chegue - como o VSliderScalar do ImGui. Numa faixa mais estreita do que o
    // número (as de 18 px do demo) não cabe: aí não se escreve nada, em vez de
    // sair por cima da faixa do lado.
    const TextMetrics valueMetrics = measureText(theme_.font, numberText, scaledFontSize());
    if (valueMetrics.width <= rect.width)
        drawText(*drawList, theme_.font, numberText,
                Vec2(rect.x + (rect.width - valueMetrics.width) * 0.5f, rect.y + theme_.padding),
                scaledFontSize(), theme_.labelText, clip);
    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    if (metrics.width > 0.0f)
        drawText(*drawList, theme_.font, text,
                Vec2(rect.x + rect.width + theme_.itemSpacing, rect.y + theme_.padding),
                scaledFontSize(), theme_.labelText, clip);

    if (changed) item_.edited = true;
    keepItemStatus(trackStatus, rect);
    return changed;
}

bool Context::vSliderFloat(StringView labelText, float& value, float minimum, float maximum,
        const Rect& bounds, unsigned flags, const char* format)
{
    return vSliderImpl(labelText, value, minimum, maximum, bounds, 3, flags, format);
}

bool Context::vSliderInt(StringView labelText, int& value, int minimum, int maximum,
        const Rect& bounds, unsigned flags, const char* format)
{
    if (maximum <= minimum) return false;
    float temporary = static_cast<float>(value);
    const bool dragged = vSliderImpl(labelText, temporary, static_cast<float>(minimum),
            static_cast<float>(maximum), bounds, -1, flags, format);
    if (!dragged) return false;
    const int rounded = temporary >= 0.0f ? static_cast<int>(temporary + 0.5f)
                                          : static_cast<int>(temporary - 0.5f);
    const int clamped = rounded < minimum ? minimum : (rounded > maximum ? maximum : rounded);
    const bool changed = value != clamped;
    value = clamped;
    if (changed) item_.edited = true;
    return changed;
}

// O drag: a caixa com o rótulo à esquerda e o valor à direita, que se arrasta
// para mudar o valor e que abre um campo de texto quando se carrega sem mexer.
// Como o slider, é um só caminho em double com o tipo a decidir o arredondamento
// e o formato do valor (ver o comentário do sliderCore).
double Context::keyStepTweak(KeyCode first, KeyCode second) const
{
    const uint32_t index = static_cast<uint32_t>(
            keyPressed_[static_cast<uint32_t>(first)] ? first : second);
    if (keyControl_[index] || keyDown_[static_cast<uint32_t>(KeyCode::Control)]) return 0.1;
    if (keyShift_[index] || keyDown_[static_cast<uint32_t>(KeyCode::Shift)]) return 10.0;
    return 1.0;
}

bool Context::dragCore(StringView labelText, double& value, double minimum, double maximum,
        double speed, const NumericKind& kind, const Rect& bounds, unsigned flags,
        const char* format)
{
    const bool integer = kind.integer;
    const bool singlePrecision = kind.singlePrecision;
    WindowState* window = currentWindow();
    if (!window || speed <= 0.0) return false;
    // O arrasto não tem direção na caixa: um intervalo ao contrário é o mesmo
    // intervalo, e um vazio prende o valor (o widget desenha-se na mesma).
    if (maximum < minimum)
    {
        const double swapped = minimum;
        minimum = maximum;
        maximum = swapped;
    }

    const WidgetId id = makeWidgetId(labelText);
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList || rect.width <= 0.0f || rect.height <= 0.0f) return false;

    // Sem formato do chamador, o valor sai no formato de sempre do
    // formatNumericValue: o inteiro inteiro e o real com até três casas, sem
    // expoente (um "%g" escrevia "1.23e+03", e o editor abria com isso).
    const char* valueFormat = format;
    const StringView text = visibleLabel(labelText);
    NumericEditState* edit = numericEdits_.find(id);
    if (!edit)
    {
        numericEdits_.put(id, NumericEditState());
        edit = numericEdits_.find(id);
    }
    if (!edit) return false;
    const uint32_t left = buttonIndex(PointerButton::Left);
    const bool hovered = itemHovered(rect, clip, id);
    const Rect visible = overlapCovered(id) ? Rect() : intersect(rect, clip);
    // No modo de edição o drag abre um campo de texto por cima: o item continua
    // a ser o drag (ver keepItemStatus).
    const ItemStatus fieldStatus = item_;
    registerFocusable(id, rect);
    if (edit->editing && (escapePressed_ || focusedWidget_ != id)) edit->editing = false;
    const bool logarithmic =
            sliderLogarithmic(static_cast<float>(minimum), static_cast<float>(maximum), flags);
    bool changed = false;
    if (!edit->editing && pointerPressedIn(visible, left) && activeWidget_ == InvalidWidgetId)
    {
        activeWidget_ = id;
        focusedWidget_ = id;
        dragWidget_ = id;
        dragStartValue_ = value;
        dragStartX_ = static_cast<double>(pointer_.pressedPosition[left].x);
        dragStartNorm_ = clampDouble(sliderNormDouble(clampDouble(value, minimum, maximum), minimum,
                                             maximum, logarithmic),
                0.0, 1.0);
        edit->moved = false;
        dragTweak_ = 1.0;
        dragLastX_ = dragStartX_;
    }
    if (!edit->editing && activeWidget_ == InvalidWidgetId && hasKeyboardFocus(id) &&
            disabledDepth_ == 0u)
    {
        if (enterPressed_)
        {
            // The same field a click opens; this Enter must not close it again.
            enterPressed_ = false;
            edit->editing = true;
            char buffer[64];
            formatNumericValue(buffer, static_cast<int>(sizeof(buffer)), value, integer,
                    valueFormat, kind.bits, kind.isSigned);
            edit->text = String(buffer);
            textCursor_ = edit->text.size();
            textAnchor_ = 0u;
            textScrollX_ = 0.0f;
            textInputWidget_ = id;
        }
        else if (navigationHere() && (leftPressed_ || rightPressed_))
        {
            const double tweak = (flags & SliderFlags::SpeedTweaks) != 0u
                                         ? keyStepTweak(KeyCode::Left, KeyCode::Right)
                                         : 1.0;
            const double step = integer && speed * tweak < 1.0 ? 1.0 : speed * tweak;
            double next = value + (rightPressed_ ? step : -step);
            if ((flags & SliderFlags::RoundToFormat) != 0u && !integer)
                for (int steps = 1; steps <= 100; ++steps)
                {
                    next = roundToFormat(value + (rightPressed_ ? step : -step) * steps,
                            valueFormat);
                    if ((singlePrecision ? roundedToFloat(next) : next) != value) break;
                }
            changed = setScalarValue(value, next, minimum, maximum, integer, true,
                    singlePrecision);
            navKeysUsed_ = true;
        }
    }
    if (activeWidget_ == id && dragWidget_ == id)
    {
        const double x = static_cast<double>(
                pointer_.released[left] ? pointer_.releasedPosition[left].x : pointer_.position.x);
        double tweak = 1.0;
        if ((flags & SliderFlags::SpeedTweaks) != 0u)
        {
            if (keyDown_[static_cast<uint32_t>(KeyCode::Alt)]) tweak *= 0.01;
            if (keyDown_[static_cast<uint32_t>(KeyCode::Shift)] || pointer_.pressedShift[left])
                tweak *= 10.0;
        }
        if (tweak != dragTweak_)
        {
            // What was already dragged stays: only the movement from here on changes.
            if (edit->moved)
            {
                dragStartValue_ = value;
                dragStartX_ = dragLastX_;
                dragStartNorm_ = clampDouble(sliderNormDouble(clampDouble(value, minimum, maximum),
                                                     minimum, maximum, logarithmic),
                        0.0, 1.0);
            }
            dragTweak_ = tweak;
        }
        dragLastX_ = x;
        const double delta = x - dragStartX_;
        if (fabs(delta) >= 3.0) edit->moved = true;
        if (edit->moved)
        {
            double next = dragStartValue_ + delta * speed * tweak;
            // Numa escala logarítmica o arrasto também é: os mesmos pixels valem
            // mais em cima do que em baixo, que é o que o slider logarítmico
            // promete (o ImGui faz o mesmo no DragBehaviorT).
            if (logarithmic)
            {
                const double norm =
                        clampDouble(dragStartNorm_ + delta * speed * tweak / (maximum - minimum),
                                0.0, 1.0);
                next = sliderValueFromNormDouble(norm, minimum, maximum, true);
            }
            if ((flags & SliderFlags::RoundToFormat) != 0u && !integer)
                next = roundToFormat(next, valueFormat);
            if ((flags & SliderFlags::WrapAround) != 0u)
            {
                const double limited = clampDouble(next, minimum, maximum);
                next = wrapSliderValueDouble(limited, value, minimum, maximum);
                changed = setScalarValue(value, next, minimum, maximum, integer, false,
                                  singlePrecision) ||
                          changed;
            }
            else
                changed = setScalarValue(value, next, minimum, maximum, integer, true,
                                  singlePrecision) ||
                          changed;
        }
        if (pointer_.released[left])
        {
            activeWidget_ = InvalidWidgetId;
            dragWidget_ = InvalidWidgetId;
            if (!edit->moved && contains(visible, pointer_.releasedPosition[left]))
            {
                edit->editing = true;
                char buffer[64];
                formatNumericValue(buffer, static_cast<int>(sizeof(buffer)), value, integer,
                        valueFormat, kind.bits, kind.isSigned);
                edit->text = String(buffer);
                textCursor_ = edit->text.size();
                textAnchor_ = 0u;
                textScrollX_ = 0.0f;
                textInputWidget_ = id;
            }
        }
    }
    if (edit->editing)
    {
        // The field is this same item, not a second one with its id.
        if (debug_) debug_->query = true;
        const bool typed = inputText(labelText, edit->text, bounds);
        if (debug_) debug_->query = false;
        if (typed)
        {
            double parsed = value;
            if (parseNumericValue(edit->text, parsed, integer, singlePrecision, valueFormat,
                        kind.bits, kind.isSigned))
                changed = setScalarValue(value, parsed, minimum, maximum, integer,
                                  (flags & SliderFlags::AllowOutOfRange) == 0u, singlePrecision) ||
                          changed;
        }
        if (enterPressed_)
        {
            edit->editing = false;
            focusedWidget_ = InvalidWidgetId;
        }
    }
    else
    {
        char number[64];
        formatNumericValue(number, static_cast<int>(sizeof(number)), value, integer, valueFormat,
                kind.bits, kind.isSigned);
        drawFrame(*drawList, rect, hovered ? theme_.buttonHovered : theme_.buttonBackground,
                hovered ? theme_.inputBorderHover : theme_.buttonBorder, theme_.borderRadius, clip);
        drawText(*drawList, theme_.font, text, Vec2(rect.x + 6, rect.y + 5), scaledFontSize(),
                theme_.buttonText, visible);
        const TextMetrics metrics = measureText(theme_.font, number, scaledFontSize());
        drawText(*drawList, theme_.font, number, Vec2(rect.right() - metrics.width - 6, rect.y + 5),
                scaledFontSize(), theme_.buttonText, visible);
    }
    if (changed) item_.edited = true;
    keepItemStatus(fieldStatus, rect);
    return changed;
}

bool Context::dragFloat(StringView labelText, float& value, float minimum, float maximum,
        float speed, const Rect& bounds, unsigned flags, const char* format)
{
    double working = static_cast<double>(value);
    const bool changed =
            dragCore(labelText, working, static_cast<double>(minimum), static_cast<double>(maximum),
                    static_cast<double>(speed), realKind(true), bounds, flags, format);
    value = static_cast<float>(working);
    return changed;
}

bool Context::dragInt(StringView labelText, int& value, int minimum, int maximum, int speed,
        const Rect& bounds, unsigned flags, const char* format)
{
    double working = static_cast<double>(value);
    dragCore(labelText, working, static_cast<double>(minimum), static_cast<double>(maximum),
            static_cast<double>(speed), intKind(), bounds, flags, format);
    const double limited =
            clampDouble(working, static_cast<double>(INT_MIN), static_cast<double>(INT_MAX));
    const int result = static_cast<int>(limited);
    if (result == value) return false;
    value = result;
    item_.edited = true;
    return true;
}

bool Context::splitter(StringView idText, float& value, float minimum, float maximum,
        SplitterAxis axis, const Rect& bounds, float thickness)
{
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    if (!window || !drawList || maximum <= minimum || thickness <= 0.0f) return false;
    const Rect area = contentRect(bounds);
    const Rect clip = contentClip();
    const float clampedValue = clamp(value, minimum, maximum);
    const Rect handle =
            axis == SplitterAxis::Vertical
                    ? Rect(area.x + clampedValue - thickness * 0.5f, area.y, thickness, area.height)
                    : Rect(area.x, area.y + clampedValue - thickness * 0.5f, area.width, thickness);
    const WidgetId id = combineIds(makeWidgetId(idText), 0x53504c4954544552ull);
    const uint32_t left = buttonIndex(PointerButton::Left);
    const bool hovered = itemHovered(handle, clip, id);
    const float along = axis == SplitterAxis::Vertical ? pointer_.position.x - area.x
                                                       : pointer_.position.y - area.y;
    if (itemPressedIn(intersect(handle, clip), left) && activeWidget_ == InvalidWidgetId)
    {
        activeWidget_ = id;
        splitterGrabOffset_ = along - clampedValue;
    }
    bool changed = false;
    if (activeWidget_ == id)
    {
        if (pointer_.down[left])
        {
            const float next = along - splitterGrabOffset_;
            const float limited = clamp(next, minimum, maximum);
            changed = limited != value;
            value = limited;
        }
        if (pointer_.released[left]) activeWidget_ = InvalidWidgetId;
    }
    drawList->addRectFilled(handle,
            hovered || activeWidget_ == id ? theme_.dialogBtnPrimary : theme_.borderColor, clip);
    return changed;
}

bool Context::splitter(StringView idText, float& value, bool& collapsed, float minimum,
        float maximum, SplitterAxis axis, const Rect& bounds, float thickness, SplitterSide side)
{
    DrawList* drawList = currentDrawList();
    const Rect area = contentRect(bounds);
    const bool vertical = axis == SplitterAxis::Vertical;
    const float extent = vertical ? area.w : area.h;
    const float length = vertical ? area.h : area.w;
    if (!currentWindow() || !drawList || !(maximum > minimum && extent > 0.0f &&
                length > 0.0f && thickness > 0.0f)) return false;

    const Rect clip = contentClip();
    const WidgetId id = combineIds(makeWidgetId(idText), 0x53504c4954544552ull);
    const bool first = side == SplitterSide::First;
    const float edge = first ? 0.0f : extent;
    const float width = thickness < extent ? thickness : extent;
    const auto handleAt = [&](float position) {
        return detail::splitterHandle(area, clamp(position - width * 0.5f, 0.0f, extent - width),
                width, vertical);
    };

    SplitterState* state = splitterStates_.find(id);
    if (!state)
    {
        SplitterState initial;
        initial.openValue = clamp(value, minimum, maximum);
        initial.collapsed = collapsed;
        initial.shown = collapsed ? edge : initial.openValue;
        splitterStates_.put(id, initial);
        state = splitterStates_.find(id);
    }
    if (!state) return false;

    const bool wasCollapsed = state->collapsed;
    const float wasShown = state->shown;
    const uint32_t left = buttonIndex(PointerButton::Left);
    const auto previousHandle = handleAt(wasCollapsed && !state->tween.active ? edge : wasShown);
    const bool enabled = disabledDepth_ == 0u && !tooltipOpen_;
    const Rect visible = intersect(previousHandle.rect, clip);
    if (enabled && visible.w > 0.0f && visible.h > 0.0f) registerFocusable(id, visible);
    const bool pressed = enabled && activeWidget_ == InvalidWidgetId &&
            itemPressedIn(visible, left);
    if (pressed)
    {
        activeWidget_ = id;
        const Vec2 point = pointer_.pressedPosition[left];
        state->gesture.begin(point, wasShown, previousHandle.hit(point.x, point.y),
                state->collapsed, doubleClicked_[left]);
        state->dragRestore = state->openValue;
    }

    if (activeWidget_ == id)
    {
        const Vec2 point = pointer_.released[left] ? pointer_.releasedPosition[left]
                                                  : pointer_.position;
        state->gesture.moved = state->gesture.moved || splitterPointerMoved_;
        const float requested = state->gesture.move(point, vertical);
        if (state->gesture.moved)
        {
            state->tween.active = false;
            state->collapsed = detail::splitterDragCollapse(requested, extent, minimum,
                    extent - maximum, first, !first) >= 0;
            state->openValue = state->collapsed ? state->dragRestore
                                                : clamp(requested, minimum, maximum);
        }
        if (pointer_.released[left])
        {
            if (state->gesture.release(point))
            {
                state->collapsed = !state->collapsed;
                state->tween.begin(wasShown, elapsedSeconds_);
            }
            activeWidget_ = InvalidWidgetId;
        }
    }

    const bool focused = enabled && hasKeyboardFocus(id);
    if (focused && activeWidget_ == InvalidWidgetId)
    {
        const auto pressedKey = [&](KeyCode key)
        {
            return isKeyPressed(key) && !keyControl_[static_cast<unsigned>(key)];
        };
        const auto decrease = vertical ? KeyCode::Left : KeyCode::Up;
        const auto increase = vertical ? KeyCode::Right : KeyCode::Down;
        if (pressedKey(KeyCode::Enter) || pressedKey(KeyCode::Space))
        {
            state->collapsed = !state->collapsed;
            state->tween.begin(wasShown, elapsedSeconds_);
        }
        else
        {
            const int direction = int(pressedKey(increase)) - int(pressedKey(decrease));
            if (direction != 0) navKeysUsed_ = true;
            if (direction && (!state->collapsed || first == (direction > 0)))
            {
                state->collapsed = false;
                state->openValue = clamp(state->openValue + direction * detail::splitterKeyStep,
                        minimum, maximum);
                state->tween.active = false;
            }
        }
    }

    const float duration = theme_.splitAnimationSeconds;
    const float target = state->collapsed ? edge : clamp(state->openValue, minimum, maximum);
    state->shown = state->tween.position(target, elapsedSeconds_, duration);
    state->tween.active = state->tween.running(elapsedSeconds_, duration);
    const auto handle = handleAt(state->shown);
    const bool hovered = itemHovered(handle.rect, clip, id);
    const bool active = activeWidget_ == id;
    const bool onGrip = hovered &&
            handle.hit(pointer_.position.x, pointer_.position.y) == detail::SplitterPart::Grip;
    if (hovered || active)
    {
        const auto resize = vertical ? PointerCursor::ResizeHorizontal : PointerCursor::ResizeVertical;
        pointerCursor_ = onGrip && !(active && state->gesture.moved) ? PointerCursor::Hand : resize;
    }
    drawList->addRectFilled(handle.rect,
            focused ? theme_.focusColor : hovered || active ? theme_.dialogBtnPrimary : theme_.borderColor,
            clip);
    const Color grip = onGrip ? theme_.splitGripHot : theme_.splitGrip;
    handle.drawGrip([&](const Vec2& point, float radius) {
        drawList->addCircleFilled(point, radius, grip, clip, 12);
    });

    value = state->shown;
    collapsed = state->collapsed;
    item_.focused = focused;
    item_.toggledOpen = collapsed != wasCollapsed;
    item_.edited = value != wasShown || item_.toggledOpen;
    return item_.edited;
}

bool Context::gizmo2D(StringView idText, Transform2D& transform, Gizmo2DMode mode,
        const Rect& bounds, const Gizmo2DOptions& options)
{
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    if (!window || !drawList || bounds.width <= 0.0f || bounds.height <= 0.0f ||
            options.axisLength <= 12.0f)
        return false;

    const Rect canvas = contentRect(bounds);
    const Rect clip = intersect(canvas, contentClip());
    if (clip.width <= 0.0f || clip.height <= 0.0f) return false;
    const WidgetId id = combineIds(makeWidgetId(idText), 0x47495a4d4f3244ull);
    Gizmo2DState* state = gizmo2DStates_.find(id);
    if (!state)
    {
        gizmo2DStates_.put(id, Gizmo2DState());
        state = gizmo2DStates_.find(id);
    }
    if (!state) return false;

    const float rotationRadians = transform.rotation * GizmoPi / 180.0f;
    const Vec2 axisX(cosf(rotationRadians), sinf(rotationRadians));
    const Vec2 axisY(sinf(rotationRadians), -cosf(rotationRadians));
    const Vec2 center(canvas.x + transform.position.x, canvas.y + transform.position.y);
    const GizmoAxis2D hoveredAxis =
            hitGizmo2D(mode, pointer_.position, center, axisX, axisY, options.axisLength);
    const uint32_t left = buttonIndex(PointerButton::Left);
    const bool pressedHere = itemPressedIn(clip, left) && activeWidget_ == InvalidWidgetId;
    if (pressedHere && hoveredAxis != GizmoAxisNone)
    {
        activeWidget_ = id;
        focusedWidget_ = id;
        state->axis = static_cast<uint8_t>(hoveredAxis);
        state->pointerStart = pointer_.pressedPosition[left];
        state->transformStart = transform;
        state->swept = 0.0f;
        state->sweptRaw = 0.0f;
    }

    bool changed = false;
    if (activeWidget_ == id)
    {
        if (pointer_.down[left] || pointer_.pressed[left] || pointer_.released[left])
        {
            const GizmoAxis2D activeAxis = static_cast<GizmoAxis2D>(state->axis);
            const float deltaX = pointer_.position.x - state->pointerStart.x;
            const float deltaY = pointer_.position.y - state->pointerStart.y;
            const float alongX = deltaX * axisX.x + deltaY * axisX.y;
            const float alongY = deltaX * axisY.x + deltaY * axisY.y;
            const Transform2D previous = transform;
            if (mode == Gizmo2DMode::Translate)
            {
                if (activeAxis == GizmoAxisXY)
                {
                    transform.position.x = snapGizmoValue(state->transformStart.position.x + deltaX,
                            options.translateSnap);
                    transform.position.y = snapGizmoValue(state->transformStart.position.y + deltaY,
                            options.translateSnap);
                }
                else if (activeAxis == GizmoAxisX)
                {
                    transform.position.x =
                            snapGizmoValue(state->transformStart.position.x + axisX.x * alongX,
                                    options.translateSnap);
                    transform.position.y =
                            snapGizmoValue(state->transformStart.position.y + axisX.y * alongX,
                                    options.translateSnap);
                }
                else if (activeAxis == GizmoAxisY)
                {
                    transform.position.x =
                            snapGizmoValue(state->transformStart.position.x + axisY.x * alongY,
                                    options.translateSnap);
                    transform.position.y =
                            snapGizmoValue(state->transformStart.position.y + axisY.y * alongY,
                                    options.translateSnap);
                }
            }
            else if (mode == Gizmo2DMode::Rotate)
            {
                const float startAngle =
                        atan2f(state->pointerStart.y - center.y, state->pointerStart.x - center.x);
                const float currentAngle =
                        atan2f(pointer_.position.y - center.y, pointer_.position.x - center.x);
                const float swept =
                        unwrapGizmoAngle(currentAngle - startAngle, state->sweptRaw, state->swept);
                const float deltaDegrees = swept * 180.0f / GizmoPi;
                transform.rotation = snapGizmoValue(state->transformStart.rotation + deltaDegrees,
                        options.rotateSnap);
            }
            else if (mode == Gizmo2DMode::Scale)
            {
                if (activeAxis == GizmoAxisXY)
                {
                    const float factor = 1.0f + (alongX + alongY) * 0.5f / options.axisLength;
                    transform.scale.x = state->transformStart.scale.x * factor;
                    transform.scale.y = state->transformStart.scale.y * factor;
                }
                else if (activeAxis == GizmoAxisX)
                {
                    transform.scale.x =
                            state->transformStart.scale.x * (1.0f + alongX / options.axisLength);
                }
                else if (activeAxis == GizmoAxisY)
                {
                    transform.scale.y =
                            state->transformStart.scale.y * (1.0f + alongY / options.axisLength);
                }
                transform.scale.x = snapGizmoScale(transform.scale.x, options.scaleSnap);
                transform.scale.y = snapGizmoScale(transform.scale.y, options.scaleSnap);
            }
            changed = previous.position.x != transform.position.x ||
                      previous.position.y != transform.position.y ||
                      previous.rotation != transform.rotation ||
                      previous.scale.x != transform.scale.x ||
                      previous.scale.y != transform.scale.y;
        }
        if (pointer_.released[left])
        {
            activeWidget_ = InvalidWidgetId;
            state->axis = static_cast<uint8_t>(GizmoAxisNone);
        }
    }

    const GizmoAxis2D activeAxis =
            activeWidget_ == id ? static_cast<GizmoAxis2D>(state->axis) : GizmoAxisNone;
    const Color xColor = hoveredAxis == GizmoAxisX || activeAxis == GizmoAxisX
                                 ? theme_.gizmoHighlight
                                 : theme_.gizmoAxisX;
    const Color yColor = hoveredAxis == GizmoAxisY || activeAxis == GizmoAxisY
                                 ? theme_.gizmoHighlight
                                 : theme_.gizmoAxisY;
    const Color centerColor = hoveredAxis == GizmoAxisXY || activeAxis == GizmoAxisXY
                                      ? theme_.gizmoHighlight
                                      : Color(245u, 200u, 75u, 255u);
    if (mode == Gizmo2DMode::Rotate)
    {
        const float radius = options.axisLength * 0.82f;
        const Color ringColor = hoveredAxis == GizmoAxisXY || activeAxis == GizmoAxisXY
                                        ? theme_.gizmoHighlight
                                        : theme_.gizmoAxisZ;
        const int segments = 32;
        for (int i = 0; i < segments; ++i)
        {
            const float first =
                    GizmoPi * 2.0f * static_cast<float>(i) / static_cast<float>(segments);
            const float second =
                    GizmoPi * 2.0f * static_cast<float>(i + 1) / static_cast<float>(segments);
            drawList->addLine(
                    Vec2(center.x + cosf(first) * radius, center.y + sinf(first) * radius),
                    Vec2(center.x + cosf(second) * radius, center.y + sinf(second) * radius),
                    ringColor, clip, 2.0f);
        }

        if (activeAxis == GizmoAxisXY)
        {
            const float startAngle =
                    atan2f(state->pointerStart.y - center.y, state->pointerStart.x - center.x);
            const float endAngle =
                    atan2f(pointer_.position.y - center.y, pointer_.position.x - center.x);
            const Vec2 startPoint(center.x + cosf(startAngle) * radius,
                    center.y + sinf(startAngle) * radius);
            const Vec2 endPoint(center.x + cosf(endAngle) * radius,
                    center.y + sinf(endAngle) * radius);
            const Color startColor(185u, 205u, 230u, 220u);
            const Color endColor(theme_.gizmoHighlight.r, theme_.gizmoHighlight.g,
                    theme_.gizmoHighlight.b, 220u);

            drawList->addLine(center, startPoint, startColor, clip, 1.5f);
            drawList->addLine(center, endPoint, endColor, clip, 2.0f);

            char angleText[32];
            snprintf(angleText, sizeof(angleText), "%.1f deg", transform.rotation);
            const TextMetrics metrics =
                    measureText(theme_.font, StringView(angleText), scaledFontSize());
            const float labelAngle = startAngle + (endAngle - startAngle) * 0.5f;
            const float labelRadius = radius + 14.0f;
            const Vec2 labelPosition(center.x + cosf(labelAngle) * labelRadius -
                                             metrics.width * 0.5f,
                    center.y + sinf(labelAngle) * labelRadius - metrics.height * 0.5f);
            drawText(*drawList, theme_.font, StringView(angleText), labelPosition, scaledFontSize(),
                    theme_.labelText, clip);
        }
        drawList->addCircleFilled(center, 5.0f, centerColor, clip);
    }
    else
    {
        const Vec2 endX(center.x + axisX.x * options.axisLength,
                center.y + axisX.y * options.axisLength);
        const Vec2 endY(center.x + axisY.x * options.axisLength,
                center.y + axisY.y * options.axisLength);
        drawList->addLine(center, endX, xColor, clip, 3.0f);
        drawList->addLine(center, endY, yColor, clip, 3.0f);
        if (mode == Gizmo2DMode::Scale)
        {
            drawList->addRectFilled(Rect(endX.x - 5.0f, endX.y - 5.0f, 10.0f, 10.0f), xColor, clip);
            drawList->addRectFilled(Rect(endY.x - 5.0f, endY.y - 5.0f, 10.0f, 10.0f), yColor, clip);
        }
        else
        {
            drawList->addCircleFilled(endX, 5.0f, xColor, clip);
            drawList->addCircleFilled(endY, 5.0f, yColor, clip);
        }
        drawList->addCircleFilled(center, 7.0f, centerColor, clip);
    }
    if (changed) item_.edited = true;
    return changed;
}

bool Context::gizmo3D(StringView idText, Transform3D& transform, Gizmo3DMode mode,
        const Rect& bounds, const float* view, const float* projection,
        const Gizmo3DOptions& options)
{
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    if (!window || !drawList || !view || !projection || options.axisLength <= 0.0f) return false;
    const Rect viewport = contentRect(bounds);
    const Rect clip = intersect(viewport, contentClip());
    if (viewport.width <= 0.0f || viewport.height <= 0.0f || clip.width <= 0.0f ||
            clip.height <= 0.0f)
        return false;

    const WidgetId id = combineIds(makeWidgetId(idText), 0x47495a4d4f3344ull);
    Gizmo3DState* state = gizmo3DStates_.find(id);
    if (!state)
    {
        gizmo3DStates_.put(id, Gizmo3DState());
        state = gizmo3DStates_.find(id);
    }
    if (!state) return false;

    const Gizmo3DProjector projector = { viewport, view, projection };
    const GizmoAxis3D hoveredAxis =
            hitGizmo3D(mode, pointer_.position, transform, projector, options.axisLength);
    const uint32_t left = buttonIndex(PointerButton::Left);
    const bool pressedHere = itemPressedIn(clip, left) && activeWidget_ == InvalidWidgetId;
    if (pressedHere && hoveredAxis != Gizmo3DAxisNone)
    {
        activeWidget_ = id;
        focusedWidget_ = id;
        state->axis = static_cast<uint8_t>(hoveredAxis);
        state->pointerStart = pointer_.pressedPosition[left];
        state->transformStart = transform;
        state->ringStart = Vec3();
        state->swept = 0.0f;
        state->sweptRaw = 0.0f;
        if (mode == Gizmo3DMode::Rotate && hoveredAxis >= Gizmo3DAxisX &&
                hoveredAxis <= Gizmo3DAxisZ)
            gizmo3DRingPoint(projector, pointer_.pressedPosition[left], transform.position,
                    gizmo3DAxisVector(hoveredAxis), state->ringStart);
    }

    bool changed = false;
    float ringSweep = 0.0f;
    const GizmoAxis3D activeAxis =
            activeWidget_ == id ? static_cast<GizmoAxis3D>(state->axis) : Gizmo3DAxisNone;
    if (activeWidget_ == id &&
            (pointer_.down[left] || pointer_.pressed[left] || pointer_.released[left]))
    {
        const float deltaX = pointer_.position.x - state->pointerStart.x;
        const float deltaY = pointer_.position.y - state->pointerStart.y;
        const Transform3D previous = transform;
        Vec2 center;
        projectGizmo3D(projector, state->transformStart.position, center);
        if (mode == Gizmo3DMode::Translate)
        {
            if (activeAxis == Gizmo3DAxisXYZ)
            {
                const float horizontal = deltaX * options.axisLength / viewport.width;
                const float vertical = -deltaY * options.axisLength / viewport.height;
                transform.position = state->transformStart.position;
                transform.position.x =
                        snapGizmoValue(transform.position.x + horizontal, options.translateSnap);
                transform.position.y =
                        snapGizmoValue(transform.position.y + vertical, options.translateSnap);
            }
            else if (activeAxis == Gizmo3DAxisXY || activeAxis == Gizmo3DAxisXZ ||
                     activeAxis == Gizmo3DAxisYZ)
            {
                const Vec3 normal = activeAxis == Gizmo3DAxisXY   ? Vec3(0.0f, 0.0f, 1.0f)
                                    : activeAxis == Gizmo3DAxisXZ ? Vec3(0.0f, 1.0f, 0.0f)
                                                                  : Vec3(1.0f, 0.0f, 0.0f);
                const Vec3 start = state->transformStart.position;
                Vec3 from;
                Vec3 to;
                transform.position = start;
                if (gizmo3DRingPoint(projector, state->pointerStart, start, normal, from) &&
                        gizmo3DRingPoint(projector, pointer_.position, start, normal, to))
                {
                    if (normal.x == 0.0f)
                        transform.position.x =
                                snapGizmoValue(start.x + to.x - from.x, options.translateSnap);
                    if (normal.y == 0.0f)
                        transform.position.y =
                                snapGizmoValue(start.y + to.y - from.y, options.translateSnap);
                    if (normal.z == 0.0f)
                        transform.position.z =
                                snapGizmoValue(start.z + to.z - from.z, options.translateSnap);
                }
            }
            else if (activeAxis >= Gizmo3DAxisX && activeAxis <= Gizmo3DAxisZ)
            {
                Vec2 endpoint;
                projectGizmo3D(projector,
                        addGizmo3D(state->transformStart.position,
                                scaleGizmo3D(gizmo3DAxisVector(activeAxis), options.axisLength)),
                        endpoint);
                const float axisX = endpoint.x - center.x;
                const float axisY = endpoint.y - center.y;
                const float lengthSquared = axisX * axisX + axisY * axisY;
                if (lengthSquared > 0.0001f)
                {
                    const float amount =
                            (deltaX * axisX + deltaY * axisY) * options.axisLength / lengthSquared;
                    const Vec3 axis = gizmo3DAxisVector(activeAxis);
                    transform.position = addGizmo3D(state->transformStart.position,
                            scaleGizmo3D(axis, snapGizmoValue(amount, options.translateSnap)));
                }
            }
        }
        else if (mode == Gizmo3DMode::Rotate)
        {
            // O anel roda pelo ângulo no plano dele, não pelo do ecrã (o anel desenhado é uma
            // elipse).
            const float startAngle =
                    atan2f(state->pointerStart.y - center.y, state->pointerStart.x - center.x);
            const float currentAngle =
                    atan2f(pointer_.position.y - center.y, pointer_.position.x - center.x);
            float swept = currentAngle - startAngle;
            if (activeAxis >= Gizmo3DAxisX && activeAxis <= Gizmo3DAxisZ)
            {
                const Vec3 normal = gizmo3DAxisVector(activeAxis);
                Vec3 local;
                if (gizmo3DRingPoint(projector, pointer_.position, state->transformStart.position,
                            normal, local))
                    swept = gizmo3DSweptAngle(normal, state->ringStart, local);
            }
            swept = unwrapGizmoAngle(swept, state->sweptRaw, state->swept);
            ringSweep = swept;
            const float amount = snapGizmoValue(swept * 180.0f / GizmoPi, options.rotateSnap);
            transform.rotation = state->transformStart.rotation;
            if (activeAxis == Gizmo3DAxisX) transform.rotation.x += amount;
            if (activeAxis == Gizmo3DAxisY || activeAxis == Gizmo3DAxisXYZ)
                transform.rotation.y += amount;
            if (activeAxis == Gizmo3DAxisZ) transform.rotation.z += amount;
        }
        else if (mode == Gizmo3DMode::Scale)
        {
            const float factor = 1.0f + (deltaX - deltaY) * 0.005f;
            transform.scale = state->transformStart.scale;
            if (activeAxis == Gizmo3DAxisX || activeAxis == Gizmo3DAxisXYZ ||
                    activeAxis == Gizmo3DAxisXY || activeAxis == Gizmo3DAxisXZ)
                transform.scale.x *= factor;
            if (activeAxis == Gizmo3DAxisY || activeAxis == Gizmo3DAxisXYZ ||
                    activeAxis == Gizmo3DAxisXY || activeAxis == Gizmo3DAxisYZ)
                transform.scale.y *= factor;
            if (activeAxis == Gizmo3DAxisZ || activeAxis == Gizmo3DAxisXYZ ||
                    activeAxis == Gizmo3DAxisXZ || activeAxis == Gizmo3DAxisYZ)
                transform.scale.z *= factor;
            transform.scale.x = snapGizmoScale(transform.scale.x, options.scaleSnap);
            transform.scale.y = snapGizmoScale(transform.scale.y, options.scaleSnap);
            transform.scale.z = snapGizmoScale(transform.scale.z, options.scaleSnap);
        }
        changed = previous.position.x != transform.position.x ||
                  previous.position.y != transform.position.y ||
                  previous.position.z != transform.position.z ||
                  previous.rotation.x != transform.rotation.x ||
                  previous.rotation.y != transform.rotation.y ||
                  previous.rotation.z != transform.rotation.z ||
                  previous.scale.x != transform.scale.x || previous.scale.y != transform.scale.y ||
                  previous.scale.z != transform.scale.z;
        if (pointer_.released[left])
        {
            activeWidget_ = InvalidWidgetId;
            state->axis = static_cast<uint8_t>(Gizmo3DAxisNone);
        }
    }

    if (options.showModel)
        drawGizmo3DModel(projector, transform, options.axisLength, clip, drawList);

    if (changed) item_.edited = true;
    Vec2 center;
    if (!projectGizmo3D(projector, transform.position, center)) return changed;
    const Color colors[] = { theme_.gizmoAxisX, theme_.gizmoAxisY, theme_.gizmoAxisZ };
    const GizmoAxis3D planeIds[] = { Gizmo3DAxisXY, Gizmo3DAxisXZ, Gizmo3DAxisYZ };
    const int planeFirst[] = { 0, 0, 1 };
    const int planeSecond[] = { 1, 2, 2 };
    const Color planeColors[] = { colors[2], colors[1], colors[0] };
    if (mode != Gizmo3DMode::Rotate)
    {
        const float offsets[][2] = { { 0.28f, 0.28f }, { 0.62f, 0.28f }, { 0.62f, 0.62f },
            { 0.28f, 0.62f } };
        for (int plane = 0; plane < 3; ++plane)
        {
            const Vec3 firstAxis =
                    gizmo3DAxisVector(static_cast<GizmoAxis3D>(planeFirst[plane] + Gizmo3DAxisX));
            const Vec3 secondAxis =
                    gizmo3DAxisVector(static_cast<GizmoAxis3D>(planeSecond[plane] + Gizmo3DAxisX));
            Vec2 corners[4];
            bool valid = true;
            for (int corner = 0; corner < 4; ++corner)
            {
                const Vec3 world = addGizmo3D(transform.position,
                        addGizmo3D(scaleGizmo3D(firstAxis, offsets[corner][0] * options.axisLength),
                                scaleGizmo3D(secondAxis, offsets[corner][1] * options.axisLength)));
                if (!projectGizmo3D(projector, world, corners[corner])) valid = false;
            }
            if (!valid) continue;
            const bool highlighted =
                    planeIds[plane] == hoveredAxis || planeIds[plane] == activeAxis;
            const Color color = highlighted
                                        ? Color(theme_.gizmoHighlight.r, theme_.gizmoHighlight.g,
                                                  theme_.gizmoHighlight.b, 100u)
                                        : Color(planeColors[plane].r, planeColors[plane].g,
                                                  planeColors[plane].b, 55u);
            drawList->addPolygonFilled(Span<const Vec2>(corners), color, clip);
            for (int corner = 0; corner < 4; ++corner)
                drawList->addLine(corners[corner], corners[(corner + 1) % 4],
                        Color(color.r, color.g, color.b, 180u), clip, 1.0f);
        }
    }
    for (uint8_t index = Gizmo3DAxisX; index <= Gizmo3DAxisZ; ++index)
    {
        const GizmoAxis3D axis = static_cast<GizmoAxis3D>(index);
        const Color color = axis == hoveredAxis || axis == activeAxis
                                    ? theme_.gizmoHighlight
                                    : colors[index - Gizmo3DAxisX];
        if (mode == Gizmo3DMode::Rotate)
        {
            Vec3 u;
            Vec3 v;
            gizmo3DRingBasis(axis, u, v);
            Vec2 previous;
            bool hasPrevious = false;
            for (int segment = 0; segment <= 40; ++segment)
            {
                const float angle = GizmoPi * 2.0f * static_cast<float>(segment) / 40.0f;
                Vec2 current;
                if (!projectGizmo3D(projector,
                            addGizmo3D(transform.position,
                                    addGizmo3D(scaleGizmo3D(u, cosf(angle) * options.axisLength),
                                            scaleGizmo3D(v, sinf(angle) * options.axisLength))),
                            current))
                    continue;
                if (hasPrevious)
                {
                    const float middle = angle - GizmoPi / 40.0f;
                    const float radialX = u.x * cosf(middle) + v.x * sinf(middle);
                    const float radialY = u.y * cosf(middle) + v.y * sinf(middle);
                    const float radialZ = u.z * cosf(middle) + v.z * sinf(middle);
                    const float facing =
                            radialX * -view[8] + radialY * -view[9] + radialZ * -view[10];
                    if (facing < 0.0f)
                        drawList->addLine(previous, current, Color(color.r, color.g, color.b, 80u),
                                clip, 2.0f);
                    else
                        drawList->addLine(previous, current, color, clip, 3.0f);
                }
                previous = current;
                hasPrevious = true;
            }
        }
        else
        {
            Vec2 endpoint;
            if (!projectGizmo3D(projector,
                        addGizmo3D(transform.position,
                                scaleGizmo3D(gizmo3DAxisVector(axis), options.axisLength)),
                        endpoint))
                continue;
            drawList->addLine(center, endpoint, color, clip, 3.0f);
            if (mode == Gizmo3DMode::Scale)
                drawList->addRectFilled(Rect(endpoint.x - 5.0f, endpoint.y - 5.0f, 10.0f, 10.0f),
                        color, clip);
            else
            {
                const float directionX = endpoint.x - center.x;
                const float directionY = endpoint.y - center.y;
                const float length = sqrtf(directionX * directionX + directionY * directionY);
                if (length > 0.001f)
                {
                    const float unitX = directionX / length;
                    const float unitY = directionY / length;
                    const Vec2 arrow[] = { Vec2(endpoint.x + unitX * 12.0f,
                                                   endpoint.y + unitY * 12.0f),
                        Vec2(endpoint.x - unitY * 5.0f, endpoint.y + unitX * 5.0f),
                        Vec2(endpoint.x + unitY * 5.0f, endpoint.y - unitX * 5.0f) };
                    drawList->addPolygonFilled(Span<const Vec2>(arrow), color, clip);
                }
            }
        }
    }
    if (mode == Gizmo3DMode::Rotate)
    {
        const float outerRadius = gizmo3DOuterRadius(projector, transform, options.axisLength);
        const Color outerColor = activeAxis == Gizmo3DAxisXYZ || hoveredAxis == Gizmo3DAxisXYZ
                                         ? theme_.gizmoHighlight
                                         : Color(185u, 185u, 190u, 120u);
        for (int segment = 0; segment < 40; ++segment)
        {
            const float first = GizmoPi * 2.0f * static_cast<float>(segment) / 40.0f;
            const float second = GizmoPi * 2.0f * static_cast<float>(segment + 1) / 40.0f;
            drawList->addLine(Vec2(center.x + cosf(first) * outerRadius,
                                      center.y + sinf(first) * outerRadius),
                    Vec2(center.x + cosf(second) * outerRadius,
                            center.y + sinf(second) * outerRadius),
                    outerColor, clip, 1.5f);
        }
        const bool turningRing = activeAxis >= Gizmo3DAxisX && activeAxis <= Gizmo3DAxisZ &&
                                 (state->ringStart.x != 0.0f || state->ringStart.y != 0.0f ||
                                         state->ringStart.z != 0.0f);
        if (turningRing)
        {
            const Vec3 normal = gizmo3DAxisVector(activeAxis);
            const float sourceLength = sqrtf(state->ringStart.x * state->ringStart.x +
                                             state->ringStart.y * state->ringStart.y +
                                             state->ringStart.z * state->ringStart.z);
            const Vec3 source(state->ringStart.x / sourceLength, state->ringStart.y / sourceLength,
                    state->ringStart.z / sourceLength);
            constexpr int steps = 24;
            Vec2 arc[steps + 1];
            bool arcValid = true;
            for (int step = 0; step <= steps; ++step)
            {
                const float angle =
                        ringSweep * static_cast<float>(step) / static_cast<float>(steps);
                const float cosine = cosf(angle);
                const float sine = sinf(angle);
                const float crossX = normal.y * source.z - normal.z * source.y;
                const float crossY = normal.z * source.x - normal.x * source.z;
                const float crossZ = normal.x * source.y - normal.y * source.x;
                const float dot = normal.x * source.x + normal.y * source.y + normal.z * source.z;
                const Vec3 turned(source.x * cosine + crossX * sine +
                                          normal.x * dot * (1.0f - cosine),
                        source.y * cosine + crossY * sine + normal.y * dot * (1.0f - cosine),
                        source.z * cosine + crossZ * sine + normal.z * dot * (1.0f - cosine));
                if (!projectGizmo3D(projector,
                            addGizmo3D(transform.position,
                                    scaleGizmo3D(turned, options.axisLength)),
                            arc[step]))
                    arcValid = false;
            }
            if (arcValid)
            {
                const Color feedback(255u, 160u, 50u, 65u);
                for (int step = 0; step < steps; ++step)
                {
                    const Vec2 wedge[] = { center, arc[step], arc[step + 1] };
                    drawList->addPolygonFilled(Span<const Vec2>(wedge), feedback, clip);
                }
                const Color edge(theme_.gizmoHighlight.r, theme_.gizmoHighlight.g,
                        theme_.gizmoHighlight.b, 200u);
                drawList->addLine(center, arc[0], edge, clip, 1.5f);
                drawList->addLine(center, arc[steps], edge, clip, 1.5f);
            }
        }
        else if (activeAxis == Gizmo3DAxisXYZ)
        {
            const float start =
                    atan2f(state->pointerStart.y - center.y, state->pointerStart.x - center.x);
            const float end =
                    atan2f(pointer_.position.y - center.y, pointer_.position.x - center.x);
            const float radius = outerRadius * 0.92f;
            const Color feedback(255u, 160u, 50u, 65u);
            for (int segment = 0; segment < 24; ++segment)
            {
                const float first = start + (end - start) * static_cast<float>(segment) / 24.0f;
                const float second =
                        start + (end - start) * static_cast<float>(segment + 1) / 24.0f;
                const Vec2 wedge[] = { center,
                    Vec2(center.x + cosf(first) * radius, center.y + sinf(first) * radius),
                    Vec2(center.x + cosf(second) * radius, center.y + sinf(second) * radius) };
                drawList->addPolygonFilled(Span<const Vec2>(wedge), feedback, clip);
            }
            const Color edge(theme_.gizmoHighlight.r, theme_.gizmoHighlight.g,
                    theme_.gizmoHighlight.b, 200u);
            drawList->addLine(center,
                    Vec2(center.x + cosf(start) * radius, center.y + sinf(start) * radius), edge,
                    clip, 1.5f);
            drawList->addLine(center,
                    Vec2(center.x + cosf(end) * radius, center.y + sinf(end) * radius), edge, clip,
                    1.5f);
        }
        char rotationText[64];
        snprintf(rotationText, sizeof(rotationText), "X %.1f  Y %.1f  Z %.1f", transform.rotation.x,
                transform.rotation.y, transform.rotation.z);
        const TextMetrics metrics =
                measureText(theme_.font, StringView(rotationText), scaledFontSize());
        const Vec2 textPosition(center.x - metrics.width * 0.5f, center.y + outerRadius + 8.0f);
        drawText(*drawList, theme_.font, StringView(rotationText),
                Vec2(textPosition.x + 1.0f, textPosition.y + 1.0f), scaledFontSize(),
                Color(0u, 0u, 0u, 180u), clip);
        drawText(*drawList, theme_.font, StringView(rotationText), textPosition, scaledFontSize(),
                theme_.labelText, clip);
    }
    drawList->addCircleFilled(center, 6.0f,
            hoveredAxis == Gizmo3DAxisXYZ || activeAxis == Gizmo3DAxisXYZ
                    ? theme_.gizmoHighlight
                    : Color(245u, 200u, 75u, 255u),
            clip);
    return changed;
}

bool Context::stepperInt(StringView labelText, int& value, int minimum, int maximum,
        const Rect& bounds)
{
    WindowState* window = currentWindow();
    if (!window || maximum < minimum) return false;

    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList || rect.width <= 0.0f || rect.height <= 0.0f) return false;

    const StringView text = visibleLabel(labelText);
    const float buttonWidth = rect.height;
    const float valueWidth = rect.height * 1.7f;
    const float controlsWidth = buttonWidth * 2.0f + valueWidth;
    const float controlsX =
            rect.x + (rect.width > controlsWidth ? rect.width - controlsWidth : 0.0f);
    const Rect decrement(controlsX, rect.y, buttonWidth, rect.height);
    const Rect valueRect(controlsX + buttonWidth, rect.y, valueWidth, rect.height);
    const Rect increment(controlsX + buttonWidth + valueWidth, rect.y, buttonWidth, rect.height);
    const WidgetId id = makeWidgetId(labelText);
    const WidgetId decrementId = combineIds(id, 1u);
    const WidgetId incrementId = combineIds(id, 2u);
    const bool decrementHovered = itemHovered(decrement, clip, decrementId);
    const bool incrementHovered = itemHovered(increment, clip, incrementId);
    const bool decrementClicked = itemClicked(decrement, clip, decrementId);
    const bool incrementClicked = itemClicked(increment, clip, incrementId);

    // A click steps and lands inside the range, also from a value that was
    // outside it.
    const int previous = value;
    if (decrementClicked)
        value = value > maximum ? maximum : (value > minimum ? value - 1 : minimum);
    if (incrementClicked)
        value = value < minimum ? minimum : (value < maximum ? value + 1 : maximum);
    const bool changed = value != previous;

    const TextMetrics labelMetrics = measureText(theme_.font, text, scaledFontSize());
    drawText(*drawList, theme_.font, text,
            Vec2(rect.x, rect.y + (rect.height - labelMetrics.height) * 0.5f), scaledFontSize(),
            theme_.labelText, clip);
    drawFrame(*drawList, decrement,
            decrementHovered ? theme_.buttonHovered : theme_.buttonBackground,
            decrementHovered ? theme_.inputBorderHover : theme_.buttonBorder, theme_.borderRadius,
            clip);
    drawFrame(*drawList, valueRect, theme_.inputBg, theme_.inputBorder, theme_.borderRadius, clip);
    drawFrame(*drawList, increment,
            incrementHovered ? theme_.buttonHovered : theme_.buttonBackground,
            incrementHovered ? theme_.inputBorderHover : theme_.buttonBorder, theme_.borderRadius,
            clip);

    const String displayed = String::number(value);
    const TextMetrics valueMetrics = measureText(theme_.font, displayed, scaledFontSize());
    const TextMetrics minusMetrics = measureText(theme_.font, StringView("-"), scaledFontSize());
    const TextMetrics plusMetrics = measureText(theme_.font, StringView("+"), scaledFontSize());
    drawText(*drawList, theme_.font, StringView("-"),
            Vec2(decrement.x + (decrement.width - minusMetrics.width) * 0.5f,
                    decrement.y + (decrement.height - minusMetrics.height) * 0.5f),
            scaledFontSize(), theme_.buttonText, clip);
    drawText(*drawList, theme_.font, displayed,
            Vec2(valueRect.x + (valueRect.width - valueMetrics.width) * 0.5f,
                    valueRect.y + (valueRect.height - valueMetrics.height) * 0.5f),
            scaledFontSize(), theme_.buttonText, clip);
    drawText(*drawList, theme_.font, StringView("+"),
            Vec2(increment.x + (increment.width - plusMetrics.width) * 0.5f,
                    increment.y + (increment.height - plusMetrics.height) * 0.5f),
            scaledFontSize(), theme_.buttonText, clip);
    if (changed) item_.edited = true;
    return changed;
}

namespace
{

String::size_type previousCodePoint(const String& text, String::size_type offset)
{
    return detail::graphemePrevious(text, offset);
}

String::size_type nextCodePoint(const String& text, String::size_type offset)
{
    return detail::graphemeNext(text, offset);
}

// 0 blank, 1 word, 2 punctuation.
int wordClass(char c)
{
    const unsigned char u = static_cast<unsigned char>(c);
    if (u <= ' ') return 0;
    if (u >= 0x80u || u == '_' || (u >= '0' && u <= '9') || (u >= 'A' && u <= 'Z') ||
            (u >= 'a' && u <= 'z'))
        return 1;
    return 2;
}

String::size_type previousWord(const String& text, String::size_type offset)
{
    while (offset != 0u && wordClass(text[offset - 1u]) == 0) --offset;
    if (offset == 0u) return 0u;
    const int kind = wordClass(text[offset - 1u]);
    while (offset != 0u && wordClass(text[offset - 1u]) == kind) --offset;
    return offset;
}

String::size_type nextWord(const String& text, String::size_type offset)
{
    if (offset >= text.size()) return text.size();
    const int kind = wordClass(text[offset]);
    while (offset < text.size() && kind != 0 && wordClass(text[offset]) == kind) ++offset;
    while (offset < text.size() && wordClass(text[offset]) == 0) ++offset;
    return offset;
}

String::size_type lineStart(const String& text, String::size_type offset)
{
    while (offset != 0u && text[offset - 1u] != '\n') --offset;
    return offset;
}

String::size_type lineEnd(const String& text, String::size_type offset)
{
    while (offset < text.size() && text[offset] != '\n') ++offset;
    return offset;
}

// The offset `column` code points into the line starting at `start`,
// clamped to that line's end.
String::size_type offsetAtColumn(const String& text, String::size_type start, int column)
{
    const String::size_type end = lineEnd(text, start);
    String::size_type offset = start;
    for (int i = 0; i < column && offset < end; ++i) offset = nextCodePoint(text, offset);
    return offset;
}

int columnOf(const String& text, String::size_type offset)
{
    int column = 0;
    for (String::size_type i = lineStart(text, offset); i < offset; i = nextCodePoint(text, i))
        ++column;
    return column;
}

// Inserts text at cursor; a single-line field drops line breaks.
bool insertText(String& value, String::size_type& cursor, const char* text,
        String::size_type length, bool multiline)
{
    bool inserted = false;
    for (String::size_type i = 0u; i < length; ++i)
    {
        if (!multiline && (text[i] == '\n' || text[i] == '\r')) continue;
        value.insert(cursor, text + i, 1u);
        ++cursor;
        inserted = true;
    }
    return inserted;
}

} // namespace

// ── Os tipos do *Scalar ──────────────────────────────────────────────────────
namespace
{

// O que está por trás do ponteiro e o double em que as widgets trabalham por
// dentro. Um tipo de 64 bits acima de 2^53 perde os bits de baixo nesta viagem,
// como no ImGui (o FLOATTYPE dele é double nestes dois tipos); um inteiro menor
// não perde nada.
double scalarToDouble(Context::ScalarType type, const void* data)
{
    switch (type)
    {
        case Context::ScalarType::S8:
            return static_cast<double>(*static_cast<const int8_t*>(data));
        case Context::ScalarType::U8:
            return static_cast<double>(*static_cast<const uint8_t*>(data));
        case Context::ScalarType::S16:
            return static_cast<double>(*static_cast<const int16_t*>(data));
        case Context::ScalarType::U16:
            return static_cast<double>(*static_cast<const uint16_t*>(data));
        case Context::ScalarType::S32:
            return static_cast<double>(*static_cast<const int32_t*>(data));
        case Context::ScalarType::U32:
            return static_cast<double>(*static_cast<const uint32_t*>(data));
        case Context::ScalarType::S64:
            return static_cast<double>(*static_cast<const int64_t*>(data));
        case Context::ScalarType::U64:
            return static_cast<double>(*static_cast<const uint64_t*>(data));
        case Context::ScalarType::Float:
            return static_cast<double>(*static_cast<const float*>(data));
        case Context::ScalarType::Double:
            return *static_cast<const double*>(data);
    }
    return 0.0;
}

void scalarFromDouble(Context::ScalarType type, void* data, double value)
{
    switch (type)
    {
        case Context::ScalarType::S8:
            *static_cast<int8_t*>(data) = scalarClampedTo<int8_t>(value, INT8_MIN, INT8_MAX);
            return;
        case Context::ScalarType::U8:
            *static_cast<uint8_t*>(data) = scalarClampedTo<uint8_t>(value, 0.0, UINT8_MAX);
            return;
        case Context::ScalarType::S16:
            *static_cast<int16_t*>(data) = scalarClampedTo<int16_t>(value, INT16_MIN, INT16_MAX);
            return;
        case Context::ScalarType::U16:
            *static_cast<uint16_t*>(data) = scalarClampedTo<uint16_t>(value, 0.0, UINT16_MAX);
            return;
        case Context::ScalarType::S32:
            *static_cast<int32_t*>(data) = scalarClampedTo<int32_t>(value, INT32_MIN, INT32_MAX);
            return;
        case Context::ScalarType::U32:
            *static_cast<uint32_t*>(data) = scalarClampedTo<uint32_t>(value, 0.0, UINT32_MAX);
            return;
        case Context::ScalarType::S64:
            *static_cast<int64_t*>(data) = scalarClampedToS64(value);
            return;
        case Context::ScalarType::U64:
            *static_cast<uint64_t*>(data) = scalarClampedToU64(value);
            return;
        case Context::ScalarType::Float:
            // Um double finito acima do maior float também não tem cast definido; o
            // infinito, esse, tem.
            if (value > FLT_MAX && value <= DBL_MAX) value = FLT_MAX;
            else if (value < -FLT_MAX && value >= -DBL_MAX)
                value = -FLT_MAX;
            *static_cast<float*>(data) = static_cast<float>(value);
            return;
        case Context::ScalarType::Double:
            *static_cast<double*>(data) = value;
            return;
    }
}

// O formato por omissão de cada tipo: é o do ImGui (o "%d" do s8 e o "%.6f" do
// double), e é o que dá o texto de um valor que não tem formato escrito à mão.
const char* scalarDefaultFormat(Context::ScalarType type)
{
    switch (type)
    {
        case Context::ScalarType::S8:
        case Context::ScalarType::S16:
        case Context::ScalarType::S32:
            return "%d";
        case Context::ScalarType::U8:
        case Context::ScalarType::U16:
        case Context::ScalarType::U32:
            return "%u";
        case Context::ScalarType::S64:
            return "%lld";
        case Context::ScalarType::U64:
            return "%llu";
        case Context::ScalarType::Float:
            return "%.3f";
        case Context::ScalarType::Double:
            return "%.6f";
    }
    return "%d";
}

} // namespace

Context::NumericKind Context::scalarKind(ScalarType type)
{
    switch (type)
    {
        case ScalarType::S8:
            return { true, false, 8, true };
        case ScalarType::U8:
            return { true, false, 8, false };
        case ScalarType::S16:
            return { true, false, 16, true };
        case ScalarType::U16:
            return { true, false, 16, false };
        case ScalarType::S32:
            return { true, false, 32, true };
        case ScalarType::U32:
            return { true, false, 32, false };
        case ScalarType::S64:
            return { true, false, 64, true };
        case ScalarType::U64:
            return { true, false, 64, false };
        case ScalarType::Float:
            return realKind(true);
        case ScalarType::Double:
            return realKind(false);
    }
    return realKind(false);
}

// ── Os flags do inputText ────────────────────────────────────────────────────
// O que se escreve (e o que se cola) passa por aqui antes de entrar no campo: os
// Chars* do ImGui, na mesma ordem e com a mesma prioridade - o primeiro que
// reconhece o carácter decide. O texto que a aplicação já tinha não passa por
// isto: estes flags são do que o utilizador escreve, não uma limpeza do valor.
bool inputTextCharAllowed(char c, unsigned flags)
{
    if ((flags & Context::InputTextFlags::CharsDecimal) != 0u)
        return (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+';
    if ((flags & Context::InputTextFlags::CharsHexadecimal) != 0u)
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') ||
               c == 'x' || c == 'X';
    if ((flags & Context::InputTextFlags::CharsScientific) != 0u)
        return (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+' || c == 'e' || c == 'E';
    if ((flags & Context::InputTextFlags::CharsNoBlank) != 0u) return c != ' ' && c != '\t';
    return true;
}

// O texto que entra, filtrado: o que não passa é deitado fora (e o que era para
// ser maiúsculo sai em maiúsculas).
void filterInputText(const char* text, size_t size, unsigned flags, String& out)
{
    for (size_t i = 0u; i < size; ++i)
    {
        char c = text[i];
        if (!inputTextCharAllowed(c, flags)) continue;
        if ((flags & Context::InputTextFlags::CharsUppercase) != 0u && c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
        out.push_back(c);
    }
}

void Context::releaseTextFocusOutside(WidgetId id, const Rect& bounds)
{
    const uint32_t left = buttonIndex(PointerButton::Left);
    if (focusedWidget_ == id && pointer_.pressed[left] &&
            !contains(bounds, pointer_.pressedPosition[left]))
    {
        focusedWidget_ = textInputWidget_ = InvalidWidgetId;
        preEdit_.clear();
    }
}

bool Context::editTextBuffer(String& value, String::size_type& cursor, bool multiline,
        unsigned flags, String::size_type* anchor)
{
    bool changed = false;
    const bool readOnly = (flags & InputTextFlags::ReadOnly) != 0u;
    textInputTakesTab_ = (!readOnly && (flags & InputTextFlags::AllowTabInput) != 0u) ||
                         (flags & InputTextFlags::CaptureTab) != 0u;
    const bool filters =
            (flags & (InputTextFlags::CharsDecimal | InputTextFlags::CharsHexadecimal |
                             InputTextFlags::CharsScientific | InputTextFlags::CharsNoBlank |
                             InputTextFlags::CharsUppercase)) != 0u;
    if (cursor > value.size()) cursor = value.size();
    String::size_type ownAnchor = cursor;
    String::size_type& mark = anchor ? *anchor : ownAnchor;
    if (mark > value.size()) mark = value.size();
    if (textHistoryWidget_ != textInputWidget_ || textHistoryValue_ != value)
    {
        textHistory_.clear();
        textHistoryWidget_ = textInputWidget_;
    }
    const bool history = (flags & InputTextFlags::NoUndoRedo) == 0u;
    if (!history) textHistory_.clear();
    using HistoryKind = detail::TextHistory::Kind;
    const auto recordEdit = [&](HistoryKind kind)
    {
        if (!history) return;
        if (!textHistory_.merges(kind, static_cast<int64_t>(cursor), mark != cursor))
            textHistory_.push({ value, static_cast<int64_t>(cursor), static_cast<int64_t>(mark) });
    };
    const auto committedEdit = [&](HistoryKind kind)
    {
        if (history) textHistory_.committed(kind, static_cast<int64_t>(cursor));
    };
    const auto eraseSelection = [&]() -> bool
    {
        if (mark == cursor) return false;
        const String::size_type begin = mark < cursor ? mark : cursor;
        value.erase(begin, (mark < cursor ? cursor : mark) - begin);
        cursor = mark = begin;
        return true;
    };
    const auto keyIndex = [](KeyCode key) { return static_cast<uint32_t>(key); };
    // Without Shift a movement drops the selection.
    const auto moved = [&](KeyCode key)
    {
        if (!anchor || !keyShift_[keyIndex(key)]) mark = cursor;
        textHistory_.breakMerge();
    };
    // Typed or pasted text, through the filters, in place of the selection.
    const auto typeText = [&](const char* text, String::size_type length, HistoryKind kind)
    {
        String filtered;
        if (filters)
        {
            for (String::size_type i = 0u; i < length; ++i)
            {
                // The breaks and tabs of a text of several lines are not filtered.
                if (multiline && (text[i] == '\n' || (text[i] == '\t' &&
                                         (flags & InputTextFlags::AllowTabInput) != 0u)))
                    filtered.push_back(text[i]);
                else
                    filterInputText(text + i, 1u, flags, filtered);
            }
            text = filtered.data();
            length = filtered.size();
        }
        String accepted;
        if (charFilter_)
        {
            const StringView input(text, length);
            StringView::size_type offset = 0u;
            while (offset < input.size())
            {
                const StringView::size_type begin = offset;
                uint32_t codepoint = 0u;
                offset += readCodePoint(input.data() + begin, input.size() - begin, codepoint);
                // The breaks and tabs of a text of several lines are not filtered.
                if ((multiline && (text[begin] == '\n' || (text[begin] == '\t' &&
                                          (flags & InputTextFlags::AllowTabInput) != 0u))) ||
                        charFilter_(codepoint, charFilterUser_))
                    for (StringView::size_type i = begin; i < offset; ++i)
                        accepted.push_back(text[i]);
            }
            text = accepted.data();
            length = accepted.size();
        }
        if (length == 0u) return;
        recordEdit(kind);
        changed = eraseSelection() || changed;
        changed = insertText(value, cursor, text, length, multiline) || changed;
        mark = cursor;
        committedEdit(kind);
    };
    if (!readOnly && history && (undoRequested_ || redoRequested_))
    {
        detail::TextHistory::State state{ value, static_cast<int64_t>(cursor),
            static_cast<int64_t>(mark) };
        if (redoRequested_ ? textHistory_.redo(state) : textHistory_.undo(state))
        {
            value = state.text;
            cursor = static_cast<String::size_type>(state.cursor);
            if (cursor > value.size()) cursor = value.size();
            mark = anchor ? static_cast<String::size_type>(state.anchor) : cursor;
            if (mark > value.size()) mark = value.size();
            changed = true;
        }
    }
    if (anchor && keyPressed_[keyIndex(KeyCode::A)] && keyControl_[keyIndex(KeyCode::A)])
    {
        mark = 0u;
        cursor = value.size();
    }
    if (leftPressed_ || rightPressed_ || multiline ||
            ((flags & InputTextFlags::CaptureUpDown) != 0u && (upPressed_ || downPressed_)))
        navKeysUsed_ = true;
    if (homePressed_)
    {
        cursor = multiline && !keyControl_[keyIndex(KeyCode::Home)] ? lineStart(value, cursor) : 0u;
        moved(KeyCode::Home);
    }
    if (endPressed_)
    {
        cursor = multiline && !keyControl_[keyIndex(KeyCode::End)] ? lineEnd(value, cursor)
                                                                   : value.size();
        moved(KeyCode::End);
    }
    if (leftPressed_)
    {
        if (keyControl_[keyIndex(KeyCode::Left)]) cursor = previousWord(value, cursor);
        else if (mark != cursor && !keyShift_[keyIndex(KeyCode::Left)])
            cursor = mark < cursor ? mark : cursor;
        else
            cursor = previousCodePoint(value, cursor);
        moved(KeyCode::Left);
    }
    if (rightPressed_)
    {
        if (keyControl_[keyIndex(KeyCode::Right)]) cursor = nextWord(value, cursor);
        else if (mark != cursor && !keyShift_[keyIndex(KeyCode::Right)])
            cursor = mark > cursor ? mark : cursor;
        else
            cursor = nextCodePoint(value, cursor);
        moved(KeyCode::Right);
    }
    if (multiline && (upPressed_ || downPressed_) && (flags & InputTextFlags::CaptureUpDown) == 0u)
    {
        const int column = columnOf(value, cursor);
        const String::size_type start = lineStart(value, cursor);
        if (upPressed_)
            cursor = start == 0u ? 0u : offsetAtColumn(value, lineStart(value, start - 1u), column);
        else
        {
            const String::size_type end = lineEnd(value, cursor);
            cursor = end == value.size() ? end : offsetAtColumn(value, end + 1u, column);
        }
        moved(upPressed_ ? KeyCode::Up : KeyCode::Down);
    }
    // Uma palavra-passe não se copia (o ImGui também desliga o copiar nela).
    // Without a selection it is the whole text that is copied or cut.
    const bool cut = keyPressed_[keyIndex(KeyCode::X)] && keyControl_[keyIndex(KeyCode::X)] &&
                     (!multiline || mark != cursor);
    if ((copyRequested_ || cut) && (flags & InputTextFlags::Password) == 0u)
    {
        const String::size_type begin = mark < cursor ? mark : cursor;
        const String::size_type end = mark < cursor ? cursor : mark;
        backend_.setClipboardText(begin == end ? value : String(value.data() + begin, end - begin));
        if (cut && !readOnly && value.size() != 0u)
        {
            recordEdit(HistoryKind::Other);
            if (begin == end)
            {
                mark = 0u;
                cursor = value.size();
            }
            changed = eraseSelection() || changed;
            committedEdit(HistoryKind::Other);
        }
    }
    // O Tab de um campo que o aceita é um tab escrito; sem isso, o Tab passa o
    // foco ao item seguinte (o advanceFocus do fim do frame) e o campo não o vê.
    if (!readOnly && (flags & InputTextFlags::AllowTabInput) != 0u && tabPressed_)
        typeText("\t", 1u, HistoryKind::Other);
    // Consumido: o foco fica onde está.
    if (textInputTakesTab_) tabPressed_ = tabShiftPressed_ = false;
    if (!readOnly && pasteRequested_)
    {
        const String clipboard = backend_.clipboardText();
        typeText(clipboard.data(), clipboard.size(), HistoryKind::Other);
    }
    if (multiline && !readOnly && enterPressed_) typeText("\n", 1u, HistoryKind::Other);
    for (ct::Vector<Event>::size_type i = 0; i < textEvents_.size() && !readOnly; ++i)
        typeText(textEvents_[i].text, textEvents_[i].textLength, HistoryKind::Type);
    textEvents_.clear();
    const auto eraseTo = [&](String::size_type target, HistoryKind kind)
    {
        if (mark == cursor && target == cursor) return;
        recordEdit(kind);
        if (mark == cursor) mark = target;
        changed = eraseSelection() || changed;
        committedEdit(kind);
    };
    if (!readOnly && backspacePressed_)
        eraseTo(keyControl_[keyIndex(KeyCode::Backspace)] ? previousWord(value, cursor)
                                                         : previousCodePoint(value, cursor),
                HistoryKind::Backspace);
    if (!readOnly && keyPressed_[keyIndex(KeyCode::Delete)])
        eraseTo(keyControl_[keyIndex(KeyCode::Delete)] ? nextWord(value, cursor)
                                                      : nextCodePoint(value, cursor),
                HistoryKind::Delete);
    textHistoryValue_ = value;
    if (changed) item_.edited = true;
    return changed;
}

String::size_type Context::textOffsetAt(const String& value, String::size_type begin,
        String::size_type end, float x, bool password) const
{
    const float dot = password ? measureText(theme_.font, StringView("*"), scaledFontSize()).width
                               : 0.0f;
    float left = 0.0f;
    String::size_type at = begin;
    while (at < end)
    {
        const String::size_type next = nextCodePoint(value, at);
        const float right =
                password ? left + dot
                         : measureText(theme_.font, StringView(value.data() + begin, next - begin),
                                   scaledFontSize())
                                   .width;
        if (x < (left + right) * 0.5f) return at;
        left = right;
        at = next;
    }
    return end;
}

void Context::selectTextWithPointer(const String& value, WidgetId id, String::size_type atPress,
        String::size_type atPointer)
{
    const uint32_t left = buttonIndex(PointerButton::Left);
    if (activeWidget_ != id && !pointer_.pressed[left]) return;
    if (pointer_.pressed[left])
    {
        textHistory_.breakMerge();
        textWordPress_ = doubleClicked_[left];
        textCursor_ = atPress;
        if (textWordPress_)
        {
            // The run under the pointer: a word, blanks or punctuation.
            String::size_type begin = atPress;
            String::size_type end = atPress;
            const int kind = wordClass(begin < value.size() ? value[begin] : ' ');
            while (begin != 0u && wordClass(value[begin - 1u]) == kind && value[begin - 1u] != '\n')
                --begin;
            while (end < value.size() && wordClass(value[end]) == kind && value[end] != '\n') ++end;
            textAnchor_ = begin;
            textCursor_ = end;
        }
        else if (!keyDown_[static_cast<uint32_t>(KeyCode::Shift)])
            textAnchor_ = textCursor_;
    }
    if (!textWordPress_ && (pointer_.position.x != pointer_.pressedPosition[left].x ||
                                   pointer_.position.y != pointer_.pressedPosition[left].y))
        textCursor_ = atPointer;
}

size_t Context::inputTextCursor() const
{
    return textInputWidget_ != InvalidWidgetId ? textCursor_ : 0u;
}

size_t Context::inputTextSelectionStart() const
{
    if (textInputWidget_ == InvalidWidgetId) return 0u;
    return textAnchor_ < textCursor_ ? textAnchor_ : textCursor_;
}

size_t Context::inputTextSelectionEnd() const
{
    if (textInputWidget_ == InvalidWidgetId) return 0u;
    return textAnchor_ < textCursor_ ? textCursor_ : textAnchor_;
}

void Context::setInputTextSelection(size_t anchor, size_t cursor)
{
    if (textInputWidget_ == InvalidWidgetId) return;
    textAnchor_ = anchor;
    textCursor_ = cursor;
}

bool Context::inputText(StringView labelText, String& value, const Rect& bounds, unsigned flags)
{
    return inputTextWithHint(labelText, StringView(), value, bounds, flags);
}

bool Context::inputTextWithHint(StringView labelText, StringView hint, String& value,
        const Rect& bounds, unsigned flags)
{
    // Taken here, so it never passes to a field other than the next one.
    const InputTextCharFilter filter = nextCharFilter_;
    nextCharFilter_ = nullptr;
    WindowState* window = currentWindow();
    if (!window) return false;

    const WidgetId id = makeWidgetId(labelText);
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    const Rect textClip = intersect(rect, clip);
    DrawList* drawList = currentDrawList();
    if (!drawList) return false;
    releaseTextFocusOutside(id, textClip);
    const bool hovered = itemHovered(rect, clip, id);
    itemClicked(rect, clip, id);
    return inputTextBody(id, rect, clip, hovered, hint, value, flags, filter);
}

bool Context::inputTextBody(WidgetId id, const Rect& rect, const Rect& clip, bool hovered,
        StringView hint, String& value, unsigned flags, InputTextCharFilter filter)
{
    DrawList* drawList = currentDrawList();
    const Rect textClip = intersect(rect, clip);
    const bool focused = hasKeyboardFocus(id);
    const bool password = (flags & InputTextFlags::Password) != 0u;
    const float leftPadding = theme_.windowPadding * 0.5f;
    const float availableWidth = rect.width - theme_.windowPadding;
    bool changed = false;
    if (focused)
    {
        const uint32_t left = buttonIndex(PointerButton::Left);
        const bool pressed = pointer_.pressed[left] && activeWidget_ == id;
        const bool entered = textInputWidget_ != id;
        if (entered)
        {
            textCursor_ = value.size();
            textAnchor_ = (flags & InputTextFlags::AutoSelectAll) != 0u ? 0u : textCursor_;
            textScrollX_ = -FLT_MAX;
            preEdit_.clear();
        }
        textInputWidget_ = id;
        wantsKeyboard_ = true;
        wantsTextInput_ = (flags & InputTextFlags::ReadOnly) == 0u;
        if ((activeWidget_ == id || pressed) &&
                !(entered && (flags & InputTextFlags::AutoSelectAll) != 0u))
        {
            // The view the pointer sees is the last frame's; an unfocused field shows its end.
            float offset = textScrollX_;
            if (offset == -FLT_MAX)
            {
                const float dots =
                        password ? measureText(theme_.font, StringView("*"), scaledFontSize()).width
                                 : 0.0f;
                float width = 0.0f;
                if (password)
                    for (String::size_type at = 0u; at < value.size();
                            at = nextCodePoint(value, at))
                        width += dots;
                else
                    width = measureText(theme_.font, StringView(value), scaledFontSize()).width;
                offset = width > availableWidth ? availableWidth - width : 0.0f;
                textScrollX_ = offset;
            }
            const float origin = rect.x + leftPadding + offset;
            selectTextWithPointer(value, id,
                    textOffsetAt(value, 0u, value.size(), pointer_.pressedPosition[left].x - origin,
                            password),
                    textOffsetAt(value, 0u, value.size(), pointer_.position.x - origin, password));
        }
        charFilter_ = filter;
        charFilterUser_ = nextCharFilterUser_;
        changed = editTextBuffer(value, textCursor_, false, flags, &textAnchor_);
        charFilter_ = nullptr;
    }
    // O Enter de um campo que o devolve é consumido aqui: quem escreveu espera pelo
    // Enter, e não pelo item seguinte a ser ativado por ele.
    // Com o flag, o que o campo devolve é o Enter e só ele (o isItemEdited
    // continua a dizer quando o texto mudou).
    const bool enterReturnsTrue = (flags & InputTextFlags::EnterReturnsTrue) != 0u;
    const bool enterReturns = enterReturnsTrue && focused && enterPressed_;
    if (enterReturns) enterPressed_ = false;
    if (!focused && !logOut_ && outOfView(rect, clip)) return false;

    const Color background = focused ? theme_.buttonHovered
                                     : (hovered ? theme_.buttonHovered : theme_.buttonBackground);
    drawFrame(*drawList, rect, background,
            focused ? theme_.focusColor : (hovered ? theme_.inputBorderHover : theme_.inputBorder),
            theme_.borderRadius, clip);
    // Uma palavra-passe vê-se como pontos: o que se desenha (e o que dá as medidas
    // do cursor) é uma cópia disfarçada, e o valor fica como está.
    String masked;
    if (password)
    {
        // Um ponto por carácter (não por byte): um acento não vira dois pontos.
        String::size_type at = 0u;
        while (at < value.size())
        {
            at = nextCodePoint(value, at);
            masked.push_back('*');
        }
    }
    // textCursor_ belongs to the field that has focus: for any other field the
    // view would run past the end of its string (and the caret math below only
    // uses it while focused).
    StringView::size_type caretBytes = 0u;
    if (focused && textCursor_ > 0)
        caretBytes = static_cast<StringView::size_type>(textCursor_) < value.size()
                             ? static_cast<StringView::size_type>(textCursor_)
                             : value.size();
    StringView::size_type drawnCaret = caretBytes;
    if (masked.size() > 0u)
    {
        // O cursor também muda de escala com a máscara (é o mesmo por carácter).
        drawnCaret = 0u;
        String::size_type at = 0u;
        while (at < caretBytes)
        {
            at = nextCodePoint(value, at);
            ++drawnCaret;
        }
        if (drawnCaret > masked.size()) drawnCaret = masked.size();
    }
    const String& plain = masked.size() > 0u ? masked : value;
    const bool composing = focused && wantsTextInput_ && preEdit_.size() != 0u;
    String composed;
    if (composing)
    {
        composed.append(plain.data(), drawnCaret);
        composed.append(preEdit_.data(), preEdit_.size());
        composed.append(plain.data() + drawnCaret, plain.size() - drawnCaret);
    }
    const StringView shown = composing ? StringView(composed) : StringView(plain);
    const TextMetrics metrics = measureText(theme_.font, shown, scaledFontSize());
    float horizontalOffset = metrics.width > availableWidth ? availableWidth - metrics.width : 0.0f;
    // The focused field keeps its view and moves it only to follow the caret.
    if (focused && textScrollX_ > horizontalOffset && metrics.width > availableWidth)
        horizontalOffset = textScrollX_ < 0.0f ? textScrollX_ : 0.0f;
    const StringView prefix(shown.data(), drawnCaret);
    const TextMetrics prefixMetrics = measureText(theme_.font, prefix, scaledFontSize());
    float caretWidth = prefixMetrics.width;
    float composedWidth = 0.0f;
    if (composing)
    {
        const uint32_t inside = preEditCursor_ < preEdit_.size() ? preEditCursor_ : static_cast<uint32_t>(preEdit_.size());
        composedWidth = measureText(theme_.font, StringView(preEdit_), scaledFontSize()).width;
        caretWidth += measureText(theme_.font, StringView(preEdit_.data(), inside), scaledFontSize()).width;
    }
    if (focused && caretWidth + horizontalOffset < 0.0f)
        horizontalOffset = -caretWidth;
    else if (focused && caretWidth + horizontalOffset > availableWidth)
        horizontalOffset = availableWidth - caretWidth;
    if (focused) textScrollX_ = horizontalOffset;
    const Vec2 textPosition(rect.x + leftPadding + horizontalOffset,
            rect.y + (rect.height - metrics.height) * 0.5f);
    if (focused && !composing && textAnchor_ != textCursor_)
    {
        const auto widthTo = [&](String::size_type offset) -> float
        {
            String::size_type drawn = offset;
            if (password)
            {
                drawn = 0u;
                for (String::size_type at = 0u; at < offset; at = nextCodePoint(value, at)) ++drawn;
            }
            return measureText(theme_.font, StringView(plain.data(), drawn), scaledFontSize()).width;
        };
        const float from = widthTo(inputTextSelectionStart());
        const float to = widthTo(inputTextSelectionEnd());
        drawList->addRectFilled(Rect(textPosition.x + from, rect.y + 4.0f, to - from,
                                        rect.height > 8.0f ? rect.height - 8.0f : rect.height),
                theme_.selectionColor, textClip);
    }
    if (value.size() == 0u && hint.size() > 0u && !composing)
        drawText(*drawList, theme_.font, hint, textPosition, scaledFontSize(), theme_.textDisabled,
                textClip);
    else
        drawText(*drawList, theme_.font, shown, textPosition, scaledFontSize(), theme_.buttonText,
                textClip);
    if (composing)
    {
        const float underlineY = textPosition.y + metrics.height - 1.0f;
        drawList->addRectFilled(Rect(textPosition.x + prefixMetrics.width, underlineY, composedWidth, 1.0f),
                theme_.buttonText, textClip);
    }
    if (focused)
    {
        const float caretX = textPosition.x + caretWidth + 1.0f;
        if (wantsTextInput_)
            textInputRect_ = Rect(caretX, rect.y + 5.0f, 1.0f, rect.height > 10.0f ? rect.height - 10.0f : 1.0f);
        drawList->addRectFilled(
                Rect(caretX, rect.y + 5.0f, 1.0f, rect.height > 10.0f ? rect.height - 10.0f : 0.0f),
                theme_.buttonText, textClip);
    }
    if (changed) item_.edited = true;
    return enterReturnsTrue ? enterReturns : changed;
}

void Context::maskLines(const String& text, String& out)
{
    out.clear();
    for (String::size_type at = 0u; at < text.size(); at = nextCodePoint(text, at))
        out.push_back(text[at] == '\n' ? '\n' : '*');
}

size_t Context::maskedOffset(const String& text, size_t offset)
{
    size_t count = 0u;
    for (String::size_type at = 0u; at < offset && at < text.size(); at = nextCodePoint(text, at))
        ++count;
    return count;
}

bool Context::inputTextMultiline(StringView labelText, String& value, const Rect& bounds,
        bool followTail, unsigned flags)
{
    const InputTextCharFilter filter = nextCharFilter_;
    nextCharFilter_ = nullptr;
    WindowState* window = currentWindow();
    if (!window) return false;

    const WidgetId id = makeWidgetId(labelText);
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList || rect.width <= 0.0f || rect.height <= 0.0f) return false;

    uint32_t lineCount = 1u;
    for (String::size_type i = 0u; i < value.size(); ++i)
    {
        if (value[i] == '\n') ++lineCount;
    }
    const TextMetrics lineMetrics = measureText(theme_.font, StringView("M"), scaledFontSize());
    const float lineHeight = lineMetrics.height > 0.0f ? lineMetrics.height : scaledFontSize();
    const float padding = theme_.textEditPadding;
    const float innerHeight = rect.height - padding * 2.0f;
    const int visibleLines =
            innerHeight >= lineHeight ? static_cast<int>(innerHeight / lineHeight) : 1;
    const int maximumScroll = static_cast<int>(lineCount) - visibleLines;
    const bool hasScrollbar = maximumScroll > 0;
    const float scrollbarWidth = hasScrollbar ? theme_.scrollbarWidth : 0.0f;
    const Rect textArea(rect.x, rect.y, rect.width - scrollbarWidth, rect.height);
    const Rect textClip =
            intersect(Rect(textArea.x + padding, textArea.y + padding,
                              textArea.width - padding * 2.0f, textArea.height - padding * 2.0f),
                    clip);
    const Rect scrollbar(rect.x + rect.width - scrollbarWidth, rect.y, scrollbarWidth, rect.height);
    const WidgetId scrollbarId = combineIds(id, 0x544558545343524Cull);
    int* scroll = textScrolls_.find(id);
    if (!scroll)
    {
        textScrolls_.put(id, 0);
        scroll = textScrolls_.find(id);
    }
    if (!scroll) return false;
    if (*scroll < 0) *scroll = 0;
    if (*scroll > maximumScroll) *scroll = maximumScroll > 0 ? maximumScroll : 0;

    releaseTextFocusOutside(id, intersect(rect, clip));
    const bool hovered = itemHovered(textArea, clip, id);
    itemClicked(textArea, clip, id);
    const bool wheelMine = ownWheelArea(id, intersect(rect, clip),
            static_cast<uint32_t>(childStack_.size()) + 1u, hasScrollbar);
    if (hasScrollbar && wheelMine && pointerOver(intersect(rect, clip)) && pointer_.wheelY != 0.0f)
    {
        const int delta = pointer_.wheelY > 0.0f ? -1 : 1;
        *scroll += delta;
        if (*scroll < 0) *scroll = 0;
        if (*scroll > maximumScroll) *scroll = maximumScroll;
        pointer_.wheelY = 0.0f; // the field took it: an enclosing area must not scroll too
    }

    Rect thumb;
    if (hasScrollbar)
    {
        const float requestedThumb =
                scrollbar.height * static_cast<float>(visibleLines) / static_cast<float>(lineCount);
        const float thumbHeight = requestedThumb > theme_.scrollbarMinThumb
                                          ? requestedThumb
                                          : theme_.scrollbarMinThumb;
        const float travel = scrollbar.height - thumbHeight;
        const float offset = maximumScroll > 0 ? travel * static_cast<float>(*scroll) /
                                                         static_cast<float>(maximumScroll)
                                               : 0.0f;
        thumb = Rect(scrollbar.x, scrollbar.y + offset, scrollbar.width, thumbHeight);
        const uint32_t left = buttonIndex(PointerButton::Left);
        const bool pressedThumb =
                pointerPressedIn(intersect(thumb, clip), left) && activeWidget_ == InvalidWidgetId;
        if (pressedThumb)
        {
            activeWidget_ = scrollbarId;
            focusedWidget_ = id;
        }
        if (activeWidget_ == scrollbarId)
        {
            if (pointer_.down[left] || pointer_.pressed[left] || pointer_.released[left])
            {
                const float normalized =
                        travel > 0.0f
                                ? clamp((pointer_.position.y - scrollbar.y - thumb.height * 0.5f) /
                                                  travel,
                                          0.0f, 1.0f)
                                : 0.0f;
                *scroll = static_cast<int>(normalized * static_cast<float>(maximumScroll) + 0.5f);
            }
            if (pointer_.released[left]) activeWidget_ = InvalidWidgetId;
        }
        const float updatedOffset = maximumScroll > 0 ? travel * static_cast<float>(*scroll) /
                                                                static_cast<float>(maximumScroll)
                                                      : 0.0f;
        thumb.y = scrollbar.y + updatedOffset;
    }

    const bool focused = hasKeyboardFocus(id);
    const bool password = (flags & InputTextFlags::Password) != 0u;
    const bool enterReturnsTrue = (flags & InputTextFlags::EnterReturnsTrue) != 0u;
    bool confirmed = false;
    bool changed = false;
    bool followCaret = false;
    if (focused)
    {
        const bool entered = textInputWidget_ != id;
        const bool selectAll = entered && (flags & InputTextFlags::AutoSelectAll) != 0u;
        if (entered)
        {
            textCursor_ = value.size();
            textAnchor_ = selectAll ? 0u : textCursor_;
            preEdit_.clear();
        }
        textInputWidget_ = id;
        wantsKeyboard_ = true;
        wantsTextInput_ = (flags & InputTextFlags::ReadOnly) == 0u;
        const String::size_type before = textCursor_;
        const uint32_t left = buttonIndex(PointerButton::Left);
        const bool pressed = pointer_.pressed[left] && activeWidget_ == id;
        if (activeWidget_ == id && !selectAll)
        {
            const auto offsetAt = [&](const Vec2& point) -> String::size_type
            {
                const float row = (point.y - textArea.y - padding) / lineHeight;
                int line = *scroll + static_cast<int>(row < 0.0f ? row - 1.0f : row);
                if (line < 0) line = 0;
                String::size_type begin = 0u;
                for (; line > 0; --line)
                {
                    const String::size_type end = lineEnd(value, begin);
                    if (end == value.size()) break;
                    begin = end + 1u;
                }
                return textOffsetAt(value, begin, lineEnd(value, begin),
                        point.x - textArea.x - padding, password);
            };
            selectTextWithPointer(value, id, offsetAt(pointer_.pressedPosition[left]),
                    offsetAt(pointer_.position));
        }
        charFilter_ = filter;
        charFilterUser_ = nextCharFilterUser_;
        if (enterPressed_)
        {
            const bool swapped = (flags & InputTextFlags::CtrlEnterForNewLine) != 0u;
            const bool confirms =
                    keyControl_[static_cast<uint32_t>(KeyCode::Enter)] != swapped;
            confirmed = enterReturnsTrue && confirms;
            if (confirmed || (swapped && confirms)) enterPressed_ = false;
        }
        changed = editTextBuffer(value, textCursor_, true, flags, &textAnchor_);
        charFilter_ = nullptr;
        // The wheel may leave the caret behind; moving it brings the view back.
        followCaret = changed || textCursor_ != before || (entered && !pressed);
    }

    if (followCaret)
    {
        uint32_t cursorLine = 0u;
        for (String::size_type i = 0u; i < textCursor_; ++i)
        {
            if (value[i] == '\n') ++cursorLine;
        }
        if (static_cast<int>(cursorLine) < *scroll) *scroll = static_cast<int>(cursorLine);
        else if (static_cast<int>(cursorLine) >= *scroll + visibleLines)
            *scroll = static_cast<int>(cursorLine) - visibleLines + 1;
        if (*scroll > maximumScroll) *scroll = maximumScroll > 0 ? maximumScroll : 0;
    }

    // Tail follow (followTail callers - the editor's output console): when
    // the text grew and the view was already at the end, keep the last line
    // visible; a view scrolled up to read history is left where it is.
    if (followTail && focusedWidget_ != id)
    {
        int* lastLineCount = textTailLines_.find(id);
        if (!lastLineCount)
        {
            textTailLines_.put(id, 0);
            lastLineCount = textTailLines_.find(id);
        }
        if (lastLineCount)
        {
            const int previousMaximum = *lastLineCount - visibleLines;
            if (static_cast<int>(lineCount) > *lastLineCount &&
                    *scroll >= (previousMaximum > 0 ? previousMaximum : 0))
                *scroll = maximumScroll > 0 ? maximumScroll : 0;
            *lastLineCount = static_cast<int>(lineCount);
        }
    }

    const Color background =
            focused ? theme_.buttonHovered : (hovered ? theme_.buttonHovered : theme_.inputBg);
    drawFrame(*drawList, rect, background,
            focused ? theme_.focusColor : (hovered ? theme_.inputBorderHover : theme_.inputBorder),
            theme_.borderRadius, clip);
    if (password) maskLines(value, textMask_);
    const String& shown = password ? textMask_ : value;
    const auto shownOffset = [&](String::size_type offset) -> String::size_type
    { return password ? maskedOffset(value, offset) : offset; };
    const String::size_type caret = focused ? shownOffset(textCursor_) : 0u;
    String composed;
    const bool composing = focused && wantsTextInput_ && !preEdit_.empty();
    if (composing)
    {
        composed.append(shown.data(), caret);
        if (password)
            for (size_t i = maskedOffset(preEdit_, preEdit_.size()); i > 0u; --i)
                composed.push_back('*');
        else
            composed.append(preEdit_.data(), preEdit_.size());
        composed.append(shown.data() + caret, shown.size() - caret);
    }
    const Vec2 textPosition(textArea.x + padding, textArea.y + padding - static_cast<float>(*scroll) * lineHeight);
    if (focused && !composing && textAnchor_ != textCursor_)
    {
        const String::size_type from = shownOffset(inputTextSelectionStart());
        const String::size_type to = shownOffset(inputTextSelectionEnd());
        String::size_type begin = 0u;
        float y = textPosition.y;
        while (begin <= to && y < textClip.bottom())
        {
            const String::size_type end = lineEnd(shown, begin);
            if (end >= from && y + lineHeight > textClip.y)
            {
                const String::size_type a = from > begin ? from : begin;
                const String::size_type b = to < end ? to : end;
                const float x0 = measureText(theme_.font,
                        StringView(shown.data() + begin, a - begin),
                        scaledFontSize()).width;
                float x1 = measureText(theme_.font, StringView(shown.data() + begin, b - begin),
                        scaledFontSize()).width;
                // A selected line break shows as a thin tail.
                if (to > end) x1 += scaledFontSize() * 0.35f;
                drawList->addRectFilled(Rect(textPosition.x + x0, y, x1 - x0, lineHeight),
                        theme_.selectionColor, textClip);
            }
            if (end >= shown.size()) break;
            begin = end + 1u;
            y += lineHeight;
        }
    }
    drawText(*drawList, theme_.font, composing ? StringView(composed) : StringView(shown),
            textPosition, scaledFontSize(), theme_.buttonText, textClip);
    if (hasScrollbar)
    {
        paintScrollbar(*drawList, scrollbar, thumb, theme_.sliderBackground, clip, scrollbarId);
    }
    if (focused)
    {
        String::size_type lineStart = 0u;
        uint32_t line = 0u;
        for (String::size_type i = 0u; i < caret; ++i)
        {
            if (shown[i] == '\n')
            {
                lineStart = i + 1u;
                ++line;
            }
        }
        const StringView linePrefix(shown.data() + lineStart, caret - lineStart);
        const TextMetrics prefixMetrics = measureText(theme_.font, linePrefix, scaledFontSize());
        float caretX = textPosition.x + prefixMetrics.width;
        const float caretY = textArea.y + padding +
                             (static_cast<float>(line) - static_cast<float>(*scroll)) * lineHeight;
        if (composing)
        {
            const size_t before =
                    password ? maskedOffset(preEdit_, preEditCursor_) : preEditCursor_;
            const StringView typed(composed.data() + caret, composed.size() - shown.size());
            const float width = measureText(theme_.font, typed, scaledFontSize()).width;
            drawList->addRectFilled(Rect(caretX, caretY + lineHeight - 1.0f, width, 1.0f), theme_.buttonText, textClip);
            caretX += measureText(theme_.font, StringView(typed.data(), before), scaledFontSize())
                              .width;
        }
        if (wantsTextInput_)
            textInputRect_ = Rect(clamp(caretX, textClip.x, textClip.right()),
                    clamp(caretY, textClip.y, textClip.bottom()), 1.0f, lineHeight);
        if (caretY >= textArea.y + padding && caretY < textArea.y + textArea.height - padding)
            drawList->addRectFilled(Rect(caretX, caretY, 1.0f, scaledFontSize()), theme_.buttonText,
                    textClip);
    }
    if (changed) item_.edited = true;
    return enterReturnsTrue ? confirmed : changed;
}

namespace
{

bool isDecimalLiteral(const String& text)
{
    String::size_type i = 0u;
    if (i < text.size() && (text[i] == '-' || text[i] == '+')) ++i;
    bool digits = false;
    while (i < text.size() && text[i] >= '0' && text[i] <= '9')
    {
        ++i;
        digits = true;
    }
    if (i < text.size() && text[i] == '.')
    {
        ++i;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9')
        {
            ++i;
            digits = true;
        }
    }
    if (!digits) return false;
    if (i < text.size() && (text[i] == 'e' || text[i] == 'E'))
    {
        ++i;
        if (i < text.size() && (text[i] == '-' || text[i] == '+')) ++i;
        bool exponentDigits = false;
        while (i < text.size() && text[i] >= '0' && text[i] <= '9')
        {
            ++i;
            exponentDigits = true;
        }
        if (!exponentDigits) return false;
    }
    return i == text.size();
}

// Um número decimal escrito por extenso, finito e dentro do double. Não passa
// por float: é isso que estragava um número com mais dígitos do que o float tem.
bool parseDoubleText(const String& text, double& result)
{
    if (!isDecimalLiteral(text)) return false;
    // (not strtod: with a comma for the decimal point in the program's locale it read "1.5" as 1; ct reads '.' in every locale)
    double parsed = 0.0;
    ct::parse_double(text.c_str(), text.c_str() + text.size(), parsed);
    if (!(parsed == parsed) || parsed > DBL_MAX || parsed < -DBL_MAX) return false;
    result = parsed;
    return true;
}

} // namespace

void Context::keepNumericEdit(WidgetId id, const String& text, bool edited)
{
    if (focusedWidget_ == id)
    {
        numericEditId_ = id;
        numericEditText_ = text;
    }
    else if (numericEditId_ == id)
    {
        numericEditId_ = InvalidWidgetId;
    }
    if (edited) item_.edited = true;
}

bool Context::editNumericText(StringView labelText, String& text, double value, const Rect& bounds,
        unsigned flags)
{
    const WidgetId id = makeWidgetId(labelText);
    // Resume the user's text unless the application changed the value since;
    // then the field shows the new value, with the caret at its end.
    if (numericEditId_ == id && numericEditValue_ == value) text = numericEditText_;
    else if (numericEditId_ == id && textInputWidget_ == id)
        textCursor_ = textAnchor_ = text.size();
    const bool edited = inputText(labelText, text, bounds, flags);
    keepNumericEdit(id, text, edited);
    return edited;
}

bool Context::numericField(StringView labelText, double& value, const NumericKind& kind,
        const Rect& bounds, const char* format, unsigned flags)
{
    const bool integer = kind.integer;
    const bool singlePrecision = kind.singlePrecision;
    const WidgetId id = makeWidgetId(labelText);
    const bool idle = currentWindow() && focusedWidget_ != id && numericEditId_ != id;
    Rect rect;
    Rect clip;
    if (idle)
    {
        // Out of view there is no text to format; it still takes its turn at Tab.
        rect = contentRect(bounds);
        clip = contentClip();
        if (!logOut_ && outOfView(rect, clip))
        {
            itemHovered(rect, clip, id);
            itemClicked(rect, clip, id);
            return false;
        }
    }
    char buffer[64];
    formatNumericValue(buffer, static_cast<int>(sizeof(buffer)), value, integer, format, kind.bits,
            kind.isSigned);
    if ((flags & InputTextFlags::DisplayEmptyRefVal) != 0u && value == 0.0) buffer[0] = 0;
    bool hovered = false;
    InputTextCharFilter filter = nullptr;
    const bool direct = idle && (flags & InputTextFlags::Password) == 0u;
    if (direct)
    {
        DrawList* drawList = currentDrawList();
        filter = nextCharFilter_;
        nextCharFilter_ = nullptr;
        if (!drawList) return false;
        hovered = itemHovered(rect, clip, id);
        itemClicked(rect, clip, id);
        if (focusedWidget_ != id)
        {
            // Nobody is writing in it: the box and the number, as inputTextBody draws them.
            drawFrame(*drawList, rect, hovered ? theme_.buttonHovered : theme_.buttonBackground,
                    hovered ? theme_.inputBorderHover : theme_.inputBorder, theme_.borderRadius,
                    clip);
            const StringView shown(buffer);
            const TextMetrics metrics = measureText(theme_.font, shown, scaledFontSize());
            const float available = rect.width - theme_.windowPadding;
            const float offset = metrics.width > available ? available - metrics.width : 0.0f;
            drawText(*drawList, theme_.font, shown,
                    Vec2(rect.x + theme_.windowPadding * 0.5f + offset,
                            rect.y + (rect.height - metrics.height) * 0.5f),
                    scaledFontSize(), theme_.buttonText, intersect(rect, clip));
            return false;
        }
    }
    String text(buffer);
    // O valor é o que o campo tinha quando o texto foi escrito: é o que faz o
    // campo mostrar o que o utilizador escreveu enquanto o escreve, e o valor novo
    // quando a aplicação o muda por fora (ver editNumericText).
    bool edited = false;
    if (direct)
    {
        edited = inputTextBody(id, rect, clip, hovered, StringView(), text, flags, filter);
        keepNumericEdit(id, text, edited);
    }
    else
        edited = editNumericText(labelText, text, value, bounds, flags);
    double parsed = value;
    bool valid = edited && parseNumericValue(text, parsed, integer, singlePrecision, format,
                                   kind.bits, kind.isSigned);
    if (edited && !valid && (flags & InputTextFlags::ParseEmptyRefVal) != 0u)
    {
        String::size_type at = 0u;
        while (at < text.size() && (text[at] == ' ' || text[at] == '\t')) ++at;
        if (at == text.size())
        {
            parsed = 0.0;
            valid = true;
        }
    }
    const bool changed = valid && parsed != value;
    if (changed) value = parsed;
    // A referência é o valor que o chamador vai guardar: um float guarda o double
    // arredondado, e sem isto o frame seguinte já não batia com ela e o texto
    // escrito era trocado pelo valor reformatado a meio da escrita.
    if (numericEditId_ == id)
        numericEditValue_ = singlePrecision ? roundedToFloat(value) : value;
    if (changed) item_.edited = true;
    return changed;
}

bool Context::inputInt(StringView labelText, int& value, const Rect& bounds, const char* format,
        unsigned flags)
{
    double field = static_cast<double>(value);
    if (!numericField(labelText, field, intKind(), bounds, format ? format : "%lld", flags))
        return false;
    // O que se escreveu pode sair do intervalo de um int: fica no limite.
    const double limited =
            clampDouble(field, static_cast<double>(INT_MIN), static_cast<double>(INT_MAX));
    const int result = static_cast<int>(limited);
    if (result == value) return false;
    value = result;
    item_.edited = true;
    return true;
}

bool Context::inputFloat(StringView labelText, float& value, const Rect& bounds, int precision,
        const char* format, unsigned flags)
{
    char spec[16];
    if (!format)
    {
        // O texto do campo é o de sempre (o String::number fazia %.*g): um zero
        // escreve-se "0" e não "0.000", que é o que faz o que se escreve à mão
        // continuar a fazer sentido.
        snprintf(spec, sizeof(spec), "%%.%dg", precision);
        format = spec;
    }
    double field = static_cast<double>(value);
    if (!numericField(labelText, field, realKind(true), bounds, format, flags)) return false;
    // O valor guardado é o do float, e é ele que o campo volta a mostrar no frame
    // seguinte: o valor de referência do campo (numericEditValue_) é o que ficou
    // guardado, senão o texto escrito à mão era perdido por uma diferença de
    // arredondamento de um float.
    if (static_cast<float>(field) == value) return false;
    value = static_cast<float>(field);
    if (numericEditId_ == makeWidgetId(labelText)) numericEditValue_ = static_cast<double>(value);
    item_.edited = true;
    return true;
}

bool Context::colorButton(StringView labelText, const Color& value, const Rect& bounds)
{
    const TextMetrics metrics = measureText(theme_.font, visibleLabel(labelText), scaledFontSize());
    return colorButtonImpl(labelText, value, bounds, metrics);
}

bool Context::colorButtonImpl(StringView labelText, const Color& value, const Rect& bounds,
        const TextMetrics& metrics, unsigned flags)
{
    WindowState* window = currentWindow();
    if (!window) return false;
    DrawList* drawList = currentDrawList();
    if (!drawList) return false;

    const StringView text = visibleLabel(labelText);
    const WidgetId id = makeWidgetId(labelText);
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    const bool hovered = itemHovered(rect, clip, id);
    const bool clicked = itemClicked(rect, clip, id);

    const bool half = (flags & ColorEditFlags::AlphaPreviewHalf) != 0u;
    const bool preview = value.a < 255u &&
                         (half || (flags & ColorEditFlags::AlphaPreview) != 0u) &&
                         rect.width > 2.0f && rect.height > 2.0f;
    const Rect inner(rect.x + 1.0f, rect.y + 1.0f, rect.width - 2.0f, rect.height - 2.0f);
    if (preview)
    {
        const float cellWidth = inner.width / 4.0f, cellHeight = inner.height / 4.0f;
        drawList->addRectFilled(inner, Color(108u, 108u, 115u, 255u), clip);
        for (int y = 0; y < 4; ++y)
            for (int x = y % 2; x < 4; x += 2)
                drawList->addRectFilled(Rect(inner.x + cellWidth * static_cast<float>(x),
                                                inner.y + cellHeight * static_cast<float>(y),
                                                cellWidth, cellHeight),
                        Color(68u, 68u, 75u, 255u), clip);
    }
    drawFrame(*drawList, rect, value, hovered ? theme_.inputBorderHover : theme_.buttonBorder,
            theme_.borderRadius, clip);
    if (preview && half)
        drawList->addRectFilled(Rect(inner.x, inner.y, inner.width * 0.5f, inner.height),
                Color(value.r, value.g, value.b, 255u), clip);
    if (hovered) drawList->addRectRounded(rect, theme_.borderRadius, theme_.focusColor, clip);

    if (labelText.size() > 0u && (flags & ColorEditFlags::NoLabel) == 0u)
    {
        drawText(*drawList, theme_.font, text,
                Vec2(rect.x + rect.width + theme_.padding,
                        rect.y + (rect.height - metrics.height) * 0.5f),
                scaledFontSize(), theme_.labelText, clip);
    }
    if (clicked) item_.edited = true;
    return clicked;
}

bool Context::colorEdit(StringView labelText, Color& value, const Rect& bounds, unsigned flags,
        const Color* reference)
{
    WindowState* window = currentWindow();
    if (!window) return false;

    const WidgetId id = makeWidgetId(labelText);
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList || rect.width <= 0.0f || rect.height <= 0.0f) return false;

    const StringView text = visibleLabel(labelText);
    const TextMetrics titleMetrics = measureText(theme_.font, text, scaledFontSize());
    // Without a visible label the picker takes the whole rect.
    const unsigned callFlags = flags;
    flags = resolveColorEditFlags(flags);
    if ((flags & ColorEditFlags::NoSidePreview) != 0u) reference = nullptr;
    const bool alphaShown = pickerAlpha_ && (flags & ColorEditFlags::NoAlphaBar) == 0u;
    // Rows only for what the call asks: a default display option is for colorEdit3/4.
    const unsigned rows = (flags & ColorEditFlags::NoInputs) != 0u
                                  ? 0u
                                  : callFlags & (ColorEditFlags::DisplayRgb |
                                                        ColorEditFlags::DisplayHsv |
                                                        ColorEditFlags::DisplayHex);
    const float rowStep = scaledWidgetHeight() + theme_.itemSpacing;
    float rowsHeight = 0.0f;
    for (unsigned row = ColorEditFlags::DisplayRgb; row <= ColorEditFlags::DisplayHex; row <<= 1)
        if ((rows & row) != 0u) rowsHeight += rowStep;
    const bool titled = text.size() != 0u && (flags & ColorEditFlags::NoLabel) == 0u;
    const bool wheel = (flags & ColorEditFlags::PickerHueWheel) != 0u;
    const float contentY = titled ? rect.y + titleMetrics.height + theme_.itemSpacing : rect.y;
    const float availableHeight = rect.y + rect.height - contentY - rowsHeight -
                                  (titled ? theme_.windowPadding * 0.5f : 0.0f);
    const float bars = (14.0f + theme_.windowPadding) *
                       ((wheel ? 0.0f : 1.0f) + (alphaShown ? 1.0f : 0.0f));
    float maximumPickerWidth =
            titled ? (rect.width - 48.0f) * 0.55f : rect.width - bars - 2.0f;
    float referenceWidth = 0.0f;
    if (reference)
    {
        referenceWidth = fmaxf(48.0f,
                measureText(theme_.font, "Original", scaledFontSize()).width);
        maximumPickerWidth = fminf(maximumPickerWidth,
                rect.width - bars - referenceWidth - theme_.windowPadding - 2.0f);
    }
    const float pickerSize =
            availableHeight < maximumPickerWidth ? availableHeight : maximumPickerWidth;
    if (pickerSize <= 0.0f) return false;

    const float spacing = theme_.windowPadding;
    const float hueWidth = 14.0f;
    const Rect saturationValue(rect.x, contentY, pickerSize, pickerSize);
    const Rect hueBar(saturationValue.x + saturationValue.width + spacing, contentY, hueWidth,
            pickerSize);
    const Rect alphaBar((wheel ? saturationValue.right() : hueBar.right()) + spacing, contentY,
            alphaShown ? hueWidth : 0.0f, pickerSize);
    // The wheel: a ring of hues around a triangle whose corners are hue, white and black.
    const Vec2 centre(saturationValue.x + pickerSize * 0.5f,
            saturationValue.y + pickerSize * 0.5f);
    const float outer = pickerSize * 0.5f;
    const float inner = fmaxf(outer - fmaxf(8.0f, pickerSize * 0.1f), outer * 0.5f);
    const float corners = fmaxf(inner - 1.0f, 1.0f);
    Vec2 corner[3];
    const auto placeCorners = [&](float turn)
    {
        for (int i = 0; i < 3; ++i)
        {
            const float angle = (turn + static_cast<float>(i) / 3.0f) * 6.2831853f;
            corner[i] = Vec2(centre.x + cosf(angle) * corners, centre.y + sinf(angle) * corners);
        }
    };
    bool edited = false;
    if (rows != 0u)
    {
        const LayoutState layout = layout_;
        float channels[4] = { static_cast<float>(value.r) / 255.0f,
            static_cast<float>(value.g) / 255.0f, static_cast<float>(value.b) / 255.0f,
            static_cast<float>(value.a) / 255.0f };
        const int count = pickerAlpha_ ? 4 : 3;
        const bool real = (flags & (ColorEditFlags::Float | ColorEditFlags::Hdr)) != 0u;
        const float cell = componentWidth(rect.width, theme_.itemSpacing, count);
        float y = contentY + pickerSize + theme_.itemSpacing;
        const auto apply = [&]()
        {
            const Color next(static_cast<uint8_t>(clamp(channels[0], 0.0f, 1.0f) * 255.0f + 0.5f),
                    static_cast<uint8_t>(clamp(channels[1], 0.0f, 1.0f) * 255.0f + 0.5f),
                    static_cast<uint8_t>(clamp(channels[2], 0.0f, 1.0f) * 255.0f + 0.5f),
                    static_cast<uint8_t>(clamp(channels[3], 0.0f, 1.0f) * 255.0f + 0.5f));
            edited = edited || next != value;
            value = next;
        };
        pushId(labelText);
        if ((rows & ColorEditFlags::DisplayRgb) != 0u)
        {
            layout_.cursor = Vec2(rect.x, y);
            y += rowStep;
            if (colorRgbFields(channels, count, real, false, cell)) apply();
        }
        if ((rows & ColorEditFlags::DisplayHsv) != 0u)
        {
            layout_.cursor = Vec2(rect.x, y);
            y += rowStep;
            // The row and the picker share the hue and saturation the colour cannot hold.
            const WidgetId hsvId = combineIds(id, 0x485356ull);
            const ColorPickerState* kept = colorPickers_.find(id);
            ColorPickerState shared = kept ? *kept : ColorPickerState();
            const bool current = shared.initialized && shared.lastColor == value;
            if (current)
            {
                for (int i = 0; i < 3; ++i) shared.last[i] = channels[i];
                colorPickers_.put(hsvId, shared);
            }
            const bool moved = colorHsvFields(channels, count, real, false, true, hsvId, cell);
            if (moved) apply();
            if (const ColorPickerState* fields = colorPickers_.find(hsvId))
            {
                ColorPickerState next = *fields;
                next.lastColor = value;
                colorPickers_.put(id, next);
            }
        }
        if ((rows & ColorEditFlags::DisplayHex) != 0u)
        {
            layout_.cursor = Vec2(rect.x, y);
            if (colorHexField(channels, count, 1.0f, rect.width)) apply();
        }
        popId();
        layout_ = layout;
    }
    if (reference)
    {
        const float x = (alphaShown ? alphaBar.right() : wheel ? saturationValue.right()
                                                               : hueBar.right()) +
                        spacing;
        const float line = scaledFontSize() + theme_.itemSpacing;
        const float side = fminf(scaledWidgetHeight() * 1.5f,
                fmaxf((pickerSize - line * 2.0f - theme_.itemSpacing) * 0.5f, 1.0f));
        const Rect currentSwatch(x, contentY + line, referenceWidth, side);
        const Rect originalSwatch(x, currentSwatch.bottom() + theme_.itemSpacing + line,
                referenceWidth, side);
        const Color original = *reference;
        const WidgetId originalId = combineIds(id, 4u);
        const bool hovered = itemHovered(originalSwatch, clip, originalId);
        if (itemClicked(originalSwatch, clip, originalId))
        {
            const Color next(original.r, original.g, original.b,
                    pickerAlpha_ ? original.a : value.a);
            edited = edited || next != value;
            value = next;
        }
        const auto swatch = [&](const Rect& where, const Color& color)
        {
            if (color.a < 255u)
            {
                drawList->addRectFilled(where, Color(108u, 108u, 115u, 255u), clip);
                drawList->addRectFilled(Rect(where.x, where.y, where.width * 0.5f,
                                                where.height * 0.5f),
                        Color(68u, 68u, 75u, 255u), clip);
                drawList->addRectFilled(Rect(where.x + where.width * 0.5f,
                                                where.y + where.height * 0.5f, where.width * 0.5f,
                                                where.height * 0.5f),
                        Color(68u, 68u, 75u, 255u), clip);
            }
            drawList->addRectFilled(where, color, clip);
        };
        drawText(*drawList, theme_.font, "Current", Vec2(x, contentY), scaledFontSize(),
                theme_.labelText, clip);
        swatch(currentSwatch, value);
        drawText(*drawList, theme_.font, "Original", Vec2(x, originalSwatch.y - line),
                scaledFontSize(), theme_.labelText, clip);
        swatch(originalSwatch, original);
        if (hovered) drawList->addRect(originalSwatch, theme_.focusColor, clip);
    }
    ColorPickerState* picker = colorPickers_.find(id);
    if (!picker)
    {
        colorPickers_.put(id, ColorPickerState());
        picker = colorPickers_.find(id);
    }
    if (!picker) return false;

    // O RGB não guarda o matiz de um cinzento: fica o último que o utilizador escolheu.
    if (!picker->initialized || picker->lastColor != value)
    {
        float nextHue = 0.0f;
        float nextSaturation = 0.0f;
        float nextBrightness = 0.0f;
        colorToHsv(value, nextHue, nextSaturation, nextBrightness);
        if (!picker->initialized || nextSaturation > 0.0001f) picker->hue = nextHue;
        picker->saturation = nextSaturation;
        picker->brightness = nextBrightness;
        picker->lastColor = value;
        picker->initialized = true;
    }

    float hue = picker->hue;
    float saturation = picker->saturation;
    float brightness = picker->brightness;
    float alpha = static_cast<float>(value.a) / 255.0f;
    bool changed = false;
    const uint32_t left = buttonIndex(PointerButton::Left);
    const WidgetId saturationValueId = combineIds(id, 1u);
    const WidgetId hueId = combineIds(id, 2u);
    const WidgetId alphaId = combineIds(id, 3u);
    itemHovered(saturationValue, clip, saturationValueId);
    if (!wheel) itemHovered(hueBar, clip, hueId);
    itemHovered(alphaBar, clip, alphaId);

    if (wheel)
    {
        if (itemPressedIn(intersect(saturationValue, clip), left) &&
                activeWidget_ == InvalidWidgetId)
        {
            const Vec2 press = pointer_.pressedPosition[left];
            const float dx = press.x - centre.x, dy = press.y - centre.y;
            const float distance = sqrtf(dx * dx + dy * dy);
            float weight[3];
            placeCorners(hue);
            triangleWeights(corner, press, weight);
            if (distance >= inner - 1.0f && distance <= outer) activeWidget_ = hueId;
            else if (weight[0] >= -0.02f && weight[1] >= -0.02f && weight[2] >= -0.02f)
                activeWidget_ = saturationValueId;
            if (activeWidget_ != InvalidWidgetId) focusedWidget_ = activeWidget_;
        }
        if (activeWidget_ == hueId || activeWidget_ == saturationValueId)
        {
            if (pointer_.down[left] || pointer_.pressed[left] || pointer_.released[left])
            {
                if (activeWidget_ == hueId)
                {
                    float nextHue = atan2f(pointer_.position.y - centre.y,
                                            pointer_.position.x - centre.x) /
                                    6.2831853f;
                    nextHue = clamp(nextHue < 0.0f ? nextHue + 1.0f : nextHue, 0.0f, 1.0f);
                    changed = changed || nextHue != hue;
                    hue = nextHue;
                }
                else
                {
                    float weight[3];
                    placeCorners(hue);
                    triangleWeights(corner, closestInTriangle(corner, pointer_.position), weight);
                    const float nextBrightness = clamp(weight[0] + weight[1], 0.0f, 1.0f);
                    const float nextSaturation =
                            nextBrightness > 0.001f
                                    ? clamp(weight[0] / nextBrightness, 0.0f, 1.0f)
                                    : saturation;
                    changed = changed || nextSaturation != saturation ||
                              nextBrightness != brightness;
                    saturation = nextSaturation;
                    brightness = nextBrightness;
                }
            }
            if (pointer_.released[left]) activeWidget_ = InvalidWidgetId;
        }
    }

    const bool pressSaturationValue = !wheel &&
                                      itemPressedIn(intersect(saturationValue, clip), left) &&
                                      activeWidget_ == InvalidWidgetId;
    if (pressSaturationValue)
    {
        activeWidget_ = saturationValueId;
        focusedWidget_ = saturationValueId;
    }
    if (!wheel && activeWidget_ == saturationValueId)
    {
        if (pointer_.down[left] || pointer_.pressed[left] || pointer_.released[left])
        {
            const float nextSaturation = clamp(
                    (pointer_.position.x - saturationValue.x) / saturationValue.width, 0.0f, 1.0f);
            const float nextBrightness =
                    1.0f - clamp((pointer_.position.y - saturationValue.y) / saturationValue.height,
                                   0.0f, 1.0f);
            changed = changed || nextSaturation != saturation || nextBrightness != brightness;
            saturation = nextSaturation;
            brightness = nextBrightness;
        }
        if (pointer_.released[left]) activeWidget_ = InvalidWidgetId;
    }

    const bool pressHue = !wheel && itemPressedIn(intersect(hueBar, clip), left) &&
                          activeWidget_ == InvalidWidgetId;
    if (pressHue)
    {
        activeWidget_ = hueId;
        focusedWidget_ = hueId;
    }
    if (!wheel && activeWidget_ == hueId)
    {
        if (pointer_.down[left] || pointer_.pressed[left] || pointer_.released[left])
        {
            const float nextHue =
                    clamp((pointer_.position.y - hueBar.y) / hueBar.height, 0.0f, 1.0f);
            changed = changed || nextHue != hue;
            hue = nextHue;
        }
        if (pointer_.released[left]) activeWidget_ = InvalidWidgetId;
    }

    const bool pressAlpha = itemPressedIn(intersect(alphaBar, clip), left) &&
                            activeWidget_ == InvalidWidgetId && alphaBar.width > 0.0f;
    if (pressAlpha)
    {
        activeWidget_ = alphaId;
        focusedWidget_ = alphaId;
    }
    if (activeWidget_ == alphaId)
    {
        if (pointer_.down[left] || pointer_.pressed[left] || pointer_.released[left])
        {
            const float nextAlpha =
                    clamp((pointer_.position.y - alphaBar.y) / alphaBar.height, 0.0f, 1.0f);
            changed = changed || nextAlpha != alpha;
            alpha = nextAlpha;
        }
        if (pointer_.released[left]) activeWidget_ = InvalidWidgetId;
    }

    if (changed)
    {
        const Color next = colorFromHsv(hue, saturation, brightness,
                static_cast<uint8_t>(alpha * 255.0f + 0.5f));
        changed = next != value;
        value = next;
        picker->hue = hue;
        picker->saturation = saturation;
        picker->brightness = brightness;
        picker->lastColor = value;
    }

    if (titled)
        drawText(*drawList, theme_.font, text, Vec2(rect.x, rect.y), scaledFontSize(),
                theme_.labelText, clip);
    // Faixas finas em vez de um quad: o quad mostraria a diagonal dos dois triângulos.
    const uint32_t saturationValueBands = 32u;
    for (uint32_t band = 0u; !wheel && band < saturationValueBands; ++band)
    {
        const float topValue =
                1.0f - static_cast<float>(band) / static_cast<float>(saturationValueBands);
        const float bottomValue =
                1.0f - static_cast<float>(band + 1u) / static_cast<float>(saturationValueBands);
        const Rect bandRect(saturationValue.x,
                saturationValue.y + saturationValue.height * static_cast<float>(band) /
                                            static_cast<float>(saturationValueBands),
                saturationValue.width,
                saturationValue.height / static_cast<float>(saturationValueBands));
        const Color topGray(static_cast<uint8_t>(topValue * 255.0f + 0.5f),
                static_cast<uint8_t>(topValue * 255.0f + 0.5f),
                static_cast<uint8_t>(topValue * 255.0f + 0.5f), 255u);
        const Color bottomGray(static_cast<uint8_t>(bottomValue * 255.0f + 0.5f),
                static_cast<uint8_t>(bottomValue * 255.0f + 0.5f),
                static_cast<uint8_t>(bottomValue * 255.0f + 0.5f), 255u);
        drawList->addRectGradient(bandRect, topGray, colorFromHsv(hue, 1.0f, topValue, 255u),
                colorFromHsv(hue, 1.0f, bottomValue, 255u), bottomGray, clip);
    }
    for (uint32_t segment = 0u; !wheel && segment < 6u; ++segment)
    {
        const float segmentHeight = hueBar.height / 6.0f;
        const Rect segmentRect(hueBar.x, hueBar.y + segmentHeight * static_cast<float>(segment),
                hueBar.width, segmentHeight);
        const Color top = colorFromHsv(static_cast<float>(segment) / 6.0f, 1.0f, 1.0f, 255u);
        const Color bottom =
                colorFromHsv(static_cast<float>(segment + 1u) / 6.0f, 1.0f, 1.0f, 255u);
        drawList->addRectGradient(segmentRect, top, top, bottom, bottom, clip);
    }
    const float checkerSize = alphaBar.height > 0.0f ? alphaBar.height / 8.0f : 0.0f;
    if (checkerSize > 0.0f)
    {
        for (uint32_t y = 0u; y < 8u; ++y)
        {
            for (uint32_t x = 0u; x < 2u; ++x)
            {
                const Color checker = (x + y) % 2u == 0u ? Color(68u, 68u, 75u, 255u)
                                                         : Color(108u, 108u, 115u, 255u);
                drawList->addRectFilled(
                        Rect(alphaBar.x + alphaBar.width * 0.5f * static_cast<float>(x),
                                alphaBar.y + checkerSize * static_cast<float>(y),
                                alphaBar.width * 0.5f, checkerSize),
                        checker, clip);
            }
        }
        const Color transparent(value.r, value.g, value.b, 0u);
        drawList->addRectGradient(alphaBar, transparent, transparent, value, value, clip);
    }

    Vec2 saturationValueCursor(saturationValue.x + saturation * saturationValue.width,
            saturationValue.y + (1.0f - brightness) * saturationValue.height);
    if (wheel)
    {
        placeCorners(hue);
        drawHueRing(*drawList, centre, inner, outer, clip);
        const Color cornerColor[3] = { colorFromHsv(hue, 1.0f, 1.0f, 255u),
            Color(255u, 255u, 255u, 255u), Color(0u, 0u, 0u, 255u) };
        drawList->addTriangleGradient(corner[0], corner[1], corner[2], cornerColor[0],
                cornerColor[1], cornerColor[2], clip);
        // A one pixel fade outside each edge.
        for (int i = 0; i < 3; ++i)
        {
            const int j = (i + 1) % 3, opposite = (i + 2) % 3;
            const Vec2 out((centre.x - corner[opposite].x) / corners,
                    (centre.y - corner[opposite].y) / corners);
            Color fadeI = cornerColor[i], fadeJ = cornerColor[j];
            fadeI.a = fadeJ.a = 0u;
            const Vec2 outerI(corner[i].x + out.x, corner[i].y + out.y);
            const Vec2 outerJ(corner[j].x + out.x, corner[j].y + out.y);
            drawList->addTriangleGradient(corner[i], corner[j], outerJ, cornerColor[i],
                    cornerColor[j], fadeJ, clip);
            drawList->addTriangleGradient(corner[i], outerJ, outerI, cornerColor[i], fadeJ, fadeI,
                    clip);
        }
        const float colored = saturation * brightness, white = brightness * (1.0f - saturation);
        const float black = 1.0f - brightness;
        saturationValueCursor = Vec2(
                corner[0].x * colored + corner[1].x * white + corner[2].x * black,
                corner[0].y * colored + corner[1].y * white + corner[2].y * black);
    }
    drawList->addCircleFilled(saturationValueCursor, 6.0f, Color(255u, 255u, 255u, 255u), clip);
    drawList->addCircleFilled(saturationValueCursor, 3.5f,
            colorFromHsv(hue, saturation, brightness, 255u), clip);
    if (wheel)
    {
        const float angle = hue * 6.2831853f, middle = (inner + outer) * 0.5f;
        const Vec2 cursor(centre.x + cosf(angle) * middle, centre.y + sinf(angle) * middle);
        const float radius = (outer - inner) * 0.5f;
        drawList->addCircleFilled(cursor, radius, Color(255u, 255u, 255u, 255u), clip);
        drawList->addCircleFilled(cursor, radius - 2.0f, colorFromHsv(hue, 1.0f, 1.0f, 255u),
                clip);
    }
    else
    {
        const float hueCursorY = hueBar.y + hue * hueBar.height;
        drawList->addRectFilled(Rect(hueBar.x - 2.0f, hueCursorY - 1.0f, hueBar.width + 4.0f, 2.0f),
                Color(255u, 255u, 255u, 255u), clip);
    }
    const float alphaCursorY = alphaBar.y + alpha * alphaBar.height;
    if (alphaShown) drawList->addRectFilled(
            Rect(alphaBar.x - 2.0f, alphaCursorY - 1.0f, alphaBar.width + 4.0f, 2.0f),
            Color(255u, 255u, 255u, 255u), clip);
    if ((flags & ColorEditFlags::OptionsMenu) != 0u)
    {
        const float channels[4] = { static_cast<float>(value.r) / 255.0f,
            static_cast<float>(value.g) / 255.0f, static_cast<float>(value.b) / 255.0f,
            static_cast<float>(value.a) / 255.0f };
        const float right = alphaShown ? alphaBar.right()
                            : wheel    ? saturationValue.right()
                                       : hueBar.right();
        colorOptionsMenu(id, Rect(rect.x, contentY, right - rect.x, pickerSize), callFlags, flags,
                channels, pickerAlpha_ ? 4 : 3, 1.0f, true);
    }
    changed = changed || edited;
    if (changed) item_.edited = true;
    return changed;
}

// Ordena e mantém o tracked no elemento que ele indicava (o que está a ser arrastado).
template<typename T, typename Key>
static void sortTracking(ct::Vector<T>& items, int& tracked, Key key)
{
    using Index = typename ct::Vector<T>::size_type;
    for (Index i = 1u; i < items.size(); ++i)
        for (Index j = i; j > 0u && key(items[j]) < key(items[j - 1u]); --j)
        {
            const T held = items[j];
            items[j] = items[j - 1u];
            items[j - 1u] = held;
            if (tracked == static_cast<int>(j)) tracked = static_cast<int>(j - 1u);
            else if (tracked == static_cast<int>(j - 1u))
                tracked = static_cast<int>(j);
        }
}

bool Context::gradientEditor(StringView idText, ct::Vector<GradientStop>& stops, int& selectedStop,
        const Rect& bounds)
{
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    if (!window || !drawList || bounds.width <= 12.0f || bounds.height <= 20.0f) return false;

    const Rect area = contentRect(bounds);
    const Rect clip = contentClip();
    const Rect bar(area.x + 6.0f, area.y + 5.0f, area.width - 12.0f, area.height - 18.0f);
    if (bar.width <= 0.0f || bar.height <= 0.0f) return false;

    for (ct::Vector<GradientStop>::size_type i = 0u; i < stops.size(); ++i)
        stops[i].position = clamp(stops[i].position, 0.0f, 1.0f);
    const auto stopKey = [](const GradientStop& stop) { return stop.position; };
    if (selectedStop >= static_cast<int>(stops.size())) selectedStop = -1;
    sortTracking(stops, selectedStop, stopKey);

    const auto sample = [&stops](float position) -> Color
    {
        if (stops.empty()) return Color(255u, 255u, 255u, 255u);
        if (position <= stops[0].position) return stops[0].color;
        for (ct::Vector<GradientStop>::size_type i = 1u; i < stops.size(); ++i)
        {
            if (position <= stops[i].position)
            {
                const float span = stops[i].position - stops[i - 1u].position;
                const float t = span > 0.00001f ? (position - stops[i - 1u].position) / span : 0.0f;
                return stops[i - 1u].color.Lerp(stops[i].color, t);
            }
        }
        return stops.back().color;
    };
    const auto handleRect = [&bar](float position) -> Rect
    {
        const float x = bar.x + clamp(position, 0.0f, 1.0f) * bar.width;
        return Rect(x - 5.0f, bar.bottom() + 2.0f, 10.0f, 10.0f);
    };

    const WidgetId id = combineIds(makeWidgetId(idText), 0x4752414449454e54ull);
    const uint32_t left = buttonIndex(PointerButton::Left);
    const uint32_t right = buttonIndex(PointerButton::Right);
    bool changed = false;
    int hit = -1;
    for (int i = static_cast<int>(stops.size()) - 1; i >= 0; --i)
    {
        if (contains(
                    handleRect(stops[static_cast<ct::Vector<GradientStop>::size_type>(i)].position),
                    pointer_.position))
        {
            hit = i;
            break;
        }
    }
    const Rect visibleArea = intersect(area, clip);
    if (itemPressedIn(visibleArea, right) && hit > 0 && hit + 1 < static_cast<int>(stops.size()))
    {
        stops.erase(stops.begin() + hit);
        selectedStop = -1;
        changed = true;
    }
    if (itemPressedIn(visibleArea, left) && activeWidget_ == InvalidWidgetId)
    {
        if (hit >= 0)
        {
            selectedStop = hit;
            activeWidget_ = id;
        }
        else if (contains(bar, pointer_.pressedPosition[left]))
        {
            const float position =
                    clamp((pointer_.pressedPosition[left].x - bar.x) / bar.width, 0.0f, 1.0f);
            stops.push_back(GradientStop(position, sample(position)));
            selectedStop = static_cast<int>(stops.size()) - 1;
            sortTracking(stops, selectedStop, stopKey);
            activeWidget_ = id;
            changed = true;
        }
    }
    if (activeWidget_ == id)
    {
        if (pointer_.down[left] && selectedStop >= 0 &&
                selectedStop < static_cast<int>(stops.size()))
        {
            GradientStop& stop =
                    stops[static_cast<ct::Vector<GradientStop>::size_type>(selectedStop)];
            const float next = clamp((pointer_.position.x - bar.x) / bar.width, 0.0f, 1.0f);
            changed = changed || stop.position != next;
            stop.position = next;
        }
        if (pointer_.released[left])
        {
            activeWidget_ = InvalidWidgetId;
            sortTracking(stops, selectedStop, stopKey);
        }
    }

    const int slices = 32;
    for (int i = 0; i < slices; ++i)
    {
        const float a = static_cast<float>(i) / static_cast<float>(slices);
        const float b = static_cast<float>(i + 1) / static_cast<float>(slices);
        drawList->addRectGradient(
                Rect(bar.x + a * bar.width, bar.y, (b - a) * bar.width + 1.0f, bar.height),
                sample(a), sample(b), sample(b), sample(a), clip);
    }
    drawList->addRect(bar, theme_.inputBorderHover, clip);
    for (ct::Vector<GradientStop>::size_type i = 0u; i < stops.size(); ++i)
    {
        const Rect handle = handleRect(stops[i].position);
        const Color border =
                static_cast<int>(i) == selectedStop ? theme_.focusColor : theme_.dialogBorder;
        drawList->addRectFilled(handle, stops[i].color, clip);
        drawList->addRect(handle, border, clip, static_cast<int>(i) == selectedStop ? 2.0f : 1.0f);
    }
    if (changed) item_.edited = true;
    return changed;
}

bool Context::curveEditor(StringView idText, ct::Vector<CurvePoint>& points, int& selectedPoint,
        const Rect& bounds, const Vec2& minimum, const Vec2& maximum)
{
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    if (!window || !drawList || bounds.width <= 24.0f || bounds.height <= 24.0f ||
            maximum.x <= minimum.x || maximum.y <= minimum.y)
        return false;
    const Rect canvas = contentRect(bounds).shrunk(6.0f);
    const Rect clip = contentClip();
    const auto pointToScreen = [&canvas, &minimum, &maximum](const CurvePoint& point) -> Vec2
    {
        return Vec2(canvas.x + (point.x - minimum.x) / (maximum.x - minimum.x) * canvas.width,
                canvas.bottom() - (point.y - minimum.y) / (maximum.y - minimum.y) * canvas.height);
    };
    const auto screenToPoint = [&canvas, &minimum, &maximum](const Vec2& position) -> CurvePoint
    {
        return CurvePoint(
                clamp(minimum.x + (position.x - canvas.x) / canvas.width * (maximum.x - minimum.x),
                        minimum.x, maximum.x),
                clamp(minimum.y + (canvas.bottom() - position.y) / canvas.height *
                                          (maximum.y - minimum.y),
                        minimum.y, maximum.y));
    };
    const auto pointKey = [](const CurvePoint& point) { return point.x; };
    if (selectedPoint >= static_cast<int>(points.size())) selectedPoint = -1;
    sortTracking(points, selectedPoint, pointKey);
    const WidgetId id = combineIds(makeWidgetId(idText), 0x4355525645454449ull);
    const uint32_t left = buttonIndex(PointerButton::Left);
    const uint32_t right = buttonIndex(PointerButton::Right);
    int hit = -1;
    for (int i = static_cast<int>(points.size()) - 1; i >= 0; --i)
    {
        const Vec2 p = pointToScreen(points[static_cast<ct::Vector<CurvePoint>::size_type>(i)]);
        if (contains(Rect(p.x - 6.0f, p.y - 6.0f, 12.0f, 12.0f), pointer_.position))
        {
            hit = i;
            break;
        }
    }
    bool changed = false;
    const Rect visibleArea = intersect(contentRect(bounds), clip);
    if (itemPressedIn(visibleArea, right) && hit > 0 && hit + 1 < static_cast<int>(points.size()))
    {
        points.erase(points.begin() + hit);
        selectedPoint = -1;
        changed = true;
    }
    if (itemPressedIn(visibleArea, left) && activeWidget_ == InvalidWidgetId)
    {
        if (hit >= 0)
        {
            selectedPoint = hit;
            activeWidget_ = id;
        }
        else if (contains(canvas, pointer_.pressedPosition[left]))
        {
            const CurvePoint point = screenToPoint(pointer_.pressedPosition[left]);
            points.push_back(point);
            selectedPoint = static_cast<int>(points.size()) - 1;
            sortTracking(points, selectedPoint, pointKey);
            activeWidget_ = id;
            changed = true;
        }
    }
    if (activeWidget_ == id)
    {
        if (pointer_.down[left] && selectedPoint >= 0 &&
                selectedPoint < static_cast<int>(points.size()))
        {
            CurvePoint next = screenToPoint(pointer_.position);
            CurvePoint& point =
                    points[static_cast<ct::Vector<CurvePoint>::size_type>(selectedPoint)];
            changed = changed || point.x != next.x || point.y != next.y;
            point = next;
        }
        if (pointer_.released[left])
        {
            activeWidget_ = InvalidWidgetId;
            sortTracking(points, selectedPoint, pointKey);
        }
    }
    drawList->addRectFilled(canvas, theme_.inputBg, clip);
    for (int line = 1; line < 4; ++line)
    {
        const float x = canvas.x + canvas.width * static_cast<float>(line) * 0.25f;
        const float y = canvas.y + canvas.height * static_cast<float>(line) * 0.25f;
        drawList->addLine(Vec2(x, canvas.y), Vec2(x, canvas.bottom()), theme_.borderColor, clip);
        drawList->addLine(Vec2(canvas.x, y), Vec2(canvas.right(), y), theme_.borderColor, clip);
    }
    for (ct::Vector<CurvePoint>::size_type i = 1u; i < points.size(); ++i)
        drawList->addLine(pointToScreen(points[i - 1u]), pointToScreen(points[i]),
                theme_.dialogBtnPrimary, clip, 2.0f);
    for (ct::Vector<CurvePoint>::size_type i = 0u; i < points.size(); ++i)
    {
        const Vec2 p = pointToScreen(points[i]);
        drawList->addCircleFilled(p, static_cast<int>(i) == selectedPoint ? 5.0f : 4.0f,
                static_cast<int>(i) == selectedPoint ? theme_.focusColor : theme_.dialogBtnPrimary,
                clip);
    }
    drawList->addRect(canvas, theme_.inputBorderHover, clip);
    if (changed) item_.edited = true;
    return changed;
}

void Context::updateTimeView(WidgetId id, const Rect& area, const Rect& ruler, TimeView& view)
{
    const WidgetId panId = combineIds(id, 0x50414e);
    const auto middle = buttonIndex(PointerButton::Middle);
    const Rect visible = intersect(area, contentClip());
    const auto left = buttonIndex(PointerButton::Left);
    const WidgetId scrollId = combineIds(id, 0x5343524f4c4c);
    const Rect scroll(ruler.x, area.bottom(), ruler.width, 12);
    const Rect controls =
            intersect(Rect(area.x, area.y, area.width, area.height + 12.0f), contentClip());
    if (itemPressedIn(controls, left) && activeWidget_ == InvalidWidgetId)
    {
        const Vec2 p = pointer_.pressedPosition[left];
        for (int i = 0; i < 3; ++i)
        {
            const Rect button(area.x + 2 + i * 36, area.y + 2, 34, 20);
            if (contains(intersect(button, contentClip()), p))
            {
                const float center = view.offset + .5f / view.zoom;
                view.zoom = i == 2 ? 1.f : clamp(view.zoom * (i == 0 ? 1.f / 1.5f : 1.5f), 1, 64);
                view.offset = clamp(center - .5f / view.zoom, 0, 1 - 1 / view.zoom);
                pointer_.pressed[left] = false;
            }
        }
        if (contains(intersect(scroll, contentClip()), p)) activeWidget_ = scrollId;
    }
    if (activeWidget_ == scrollId)
    {
        const float x =
                pointer_.released[left] ? pointer_.releasedPosition[left].x : pointer_.position.x;
        view.offset = clamp((x - scroll.x) / scroll.width - .5f / view.zoom, 0, 1 - 1 / view.zoom);
        if (pointer_.released[left] || !pointer_.down[left])
        {
            activeWidget_ = InvalidWidgetId;
            pointer_.pressed[left] = false;
        }
    }
    const bool wheelMine =
            ownWheelArea(id, visible, static_cast<uint32_t>(childStack_.size()) + 1u, true);
    if (wheelMine && disabledDepth_ == 0u && pointerOver(visible) &&
            activeWidget_ == InvalidWidgetId && pointer_.wheelY != 0)
    {
        const float anchor = clamp((pointer_.position.x - ruler.x) / ruler.width, 0, 1);
        const float at = view.offset + anchor / view.zoom;
        view.zoom = clamp(view.zoom * powf(1.2f, pointer_.wheelY), 1, 64);
        view.offset = clamp(at - anchor / view.zoom, 0, 1 - 1 / view.zoom);
        pointer_.wheelY = 0;
    }
    if (itemPressedIn(visible, middle) && activeWidget_ == InvalidWidgetId)
    {
        activeWidget_ = panId;
        view.panX = pointer_.pressedPosition[middle].x;
        view.panOffset = view.offset;
    }
    if (activeWidget_ == panId)
    {
        const float x = pointer_.released[middle] ? pointer_.releasedPosition[middle].x
                                                  : pointer_.position.x;
        view.offset = clamp(view.panOffset - (x - view.panX) / (ruler.width * view.zoom), 0,
                1 - 1 / view.zoom);
        if (pointer_.released[middle] || !pointer_.down[middle]) activeWidget_ = InvalidWidgetId;
    }
}

void Context::drawTimeRuler(const Rect& area, const Rect& ruler, const TimeView& view, int first,
        double count)
{
    DrawList* draw = currentDrawList();
    if (!draw || count <= 0) return;
    const Rect clip = intersect(contentClip(), Rect(ruler.x, area.y, ruler.width, area.height));
    const double pixelsPerFrame = ruler.width * view.zoom / count;
    double step = 1;
    while (step * pixelsPerFrame < 60) step *= 2;
    const double visibleFirst = first + view.offset * count;
    const double visibleLast = visibleFirst + count / view.zoom;
    for (double tick = ceil(visibleFirst / step) * step;
            tick <= visibleLast && tick <= first + count; tick += step)
    {
        const float x = ruler.x + static_cast<float>((tick - visibleFirst) * pixelsPerFrame);
        char label[32];
        snprintf(label, sizeof(label), "%.0f", tick);
        draw->addLine(Vec2(x, area.y), Vec2(x, area.bottom()), theme_.borderColor, clip);
        drawText(*draw, theme_.font, label, Vec2(x + 3, area.y + 4), scaledFontSize() * .75f,
                theme_.labelText, clip);
    }
}

void Context::drawTimeView(const Rect& area, const Rect& ruler, const TimeView& view)
{
    DrawList* draw = currentDrawList();
    if (!draw) return;
    const Rect clip = contentClip();
    const char* labels[] = { "-", "+", "Fit" };
    for (int i = 0; i < 3; ++i)
    {
        const Rect button(area.x + 2 + i * 36, area.y + 2, 34, 20);
        draw->addRectFilled(button, theme_.buttonBackground, clip);
        drawText(*draw, theme_.font, labels[i], Vec2(button.x + 6, button.y + 3),
                scaledFontSize() * .8f, theme_.buttonText, intersect(button, clip));
    }
    const Rect scroll(ruler.x, area.bottom(), ruler.width, 12);
    draw->addRectFilled(scroll, theme_.panelColor, clip);
    draw->addRectFilled(
            Rect(scroll.x + view.offset * scroll.width, scroll.y + 2, scroll.width / view.zoom, 8),
            theme_.sliderHandle, clip);
}

bool Context::sequencer(StringView idText, ct::Vector<SequencerTrack>& tracks, int firstFrame,
        int lastFrame, int& currentFrame, int& selectedTrack, const Rect& bounds)
{
    DrawList* list = currentDrawList();
    if (!currentWindow() || !list || lastFrame < firstFrame || bounds.width < 100 ||
            bounds.height < 48)
        return false;
    Rect area = contentRect(bounds);
    area.height -= 14;
    const Rect clip = intersect(area, contentClip());
    const float names = area.width < 180 ? area.width * .35f : 140.f, rulerHeight = 24.f,
                rowHeight = 24.f;
    const Rect ruler(area.x + names, area.y, area.width - names, rulerHeight);
    if (ruler.width <= 0.0f) return false; // nothing to lay out: the time maths divides by it
    const int count = lastFrame - firstFrame + 1;
    const WidgetId viewId = makeWidgetId(idText);
    if (!timeViews_.find(viewId)) timeViews_.put(viewId, TimeView());
    TimeView& view = *timeViews_.find(viewId);
    updateTimeView(viewId, area, ruler, view);
    const auto frameX = [&](int frame)
    {
        return ruler.x + ((frame - firstFrame) / static_cast<float>(count) - view.offset) *
                                 ruler.width * view.zoom;
    };
    const auto frameAt = [&](float x)
    {
        return clamp(firstFrame + static_cast<int>(((x - ruler.x) / (ruler.width * view.zoom) +
                                                           view.offset) *
                                                   count),
                firstFrame, lastFrame);
    };
    currentFrame = clamp(currentFrame, firstFrame, lastFrame);
    const WidgetId id = makeWidgetId(idText);
    SequenceDrag* drag = sequenceDrags_.find(id);
    if (!drag)
    {
        sequenceDrags_.put(id, SequenceDrag());
        drag = sequenceDrags_.find(id);
    }
    if (!drag) return false;
    bool changed = false;
    const uint32_t left = buttonIndex(PointerButton::Left);
    if (itemPressedIn(clip, left) && activeWidget_ == InvalidWidgetId)
    {
        const Vec2 p = pointer_.pressedPosition[left];
        if (contains(ruler, p))
        {
            const int next = frameAt(p.x);
            changed = next != currentFrame;
            currentFrame = next;
        }
        else if (contains(intersect(area, clip), p) && p.y >= ruler.bottom())
        {
            const int row = static_cast<int>((p.y - ruler.bottom()) / rowHeight);
            if (row >= 0 && row < static_cast<int>(tracks.size()))
            {
                selectedTrack = row;
                const auto& t = tracks[row];
                const Rect bar(frameX(t.startFrame), ruler.bottom() + row * rowHeight + 3,
                        frameX(t.endFrame + 1) - frameX(t.startFrame), rowHeight - 6);
                if (contains(bar, p) && t.startFrame >= firstFrame && t.endFrame <= lastFrame &&
                        t.endFrame >= t.startFrame)
                {
                    activeWidget_ = id;
                    drag->row = row;
                    drag->start = t.startFrame;
                    drag->end = t.endFrame;
                    drag->x = p.x;
                    drag->mode = p.x < bar.x + 5 ? 1 : (p.x > bar.right() - 5 ? 2 : 3);
                }
            }
        }
    }
    if (activeWidget_ == id && drag->row >= 0 && drag->row < static_cast<int>(tracks.size()))
    {
        auto& t = tracks[drag->row];
        const float x =
                pointer_.released[left] ? pointer_.releasedPosition[left].x : pointer_.position.x;
        const int delta =
                static_cast<int>(roundf((x - drag->x) * count / (ruler.width * view.zoom)));
        int start = drag->start, end = drag->end;
        if (drag->mode == 1) start = clamp(start + delta, firstFrame, end);
        else if (drag->mode == 2)
            end = clamp(end + delta, start, lastFrame);
        else
        {
            start = clamp(start + delta, firstFrame, lastFrame - (end - start));
            end = start + drag->end - drag->start;
        }
        changed = changed || t.startFrame != start || t.endFrame != end;
        t.startFrame = start;
        t.endFrame = end;
        if (pointer_.released[left])
        {
            activeWidget_ = InvalidWidgetId;
            drag->row = -1;
        }
    }
    list->addRectFilled(area, theme_.inputBg, clip);
    list->addRectFilled(Rect(area.x, area.y, names, area.height), theme_.panelColor, clip);
    const Rect timeClip = intersect(clip, Rect(ruler.x, area.y, ruler.width, area.height));
    drawTimeRuler(area, ruler, view, firstFrame, count);
    for (ct::Vector<SequencerTrack>::size_type i = 0; i < tracks.size(); ++i)
    {
        const float y = ruler.bottom() + i * rowHeight;
        if (y >= area.bottom()) break;
        const SequencerTrack& t = tracks[i];
        drawText(*list, theme_.font, t.label, Vec2(area.x + 6, y + 4), scaledFontSize() * .85f,
                theme_.dialogText, clip);
        Rect bar(frameX(t.startFrame), y + 3, frameX(t.endFrame + 1) - frameX(t.startFrame),
                rowHeight - 6);
        list->addRectFilled(bar, t.color, timeClip);
        if (bar.width >= 10)
        {
            list->addRectFilled(Rect(bar.x + 2, bar.y + 3, 2, bar.height - 6), theme_.buttonText,
                    timeClip);
            list->addRectFilled(Rect(bar.right() - 4, bar.y + 3, 2, bar.height - 6),
                    theme_.buttonText, timeClip);
        }
        list->addRect(bar,
                static_cast<int>(i) == selectedTrack ? theme_.focusColor : theme_.dialogBorder,
                timeClip);
        list->addLine(Vec2(area.x, y + rowHeight), Vec2(area.right(), y + rowHeight),
                theme_.borderColor, clip);
    }
    const float playhead = frameX(currentFrame);
    list->addLine(Vec2(playhead, ruler.y), Vec2(playhead, area.bottom()), theme_.focusColor,
            timeClip, 2);
    list->addRect(area, theme_.inputBorderHover, clip);
    drawTimeView(area, ruler, view);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::timeline(StringView idText, ct::Vector<TimelineTrack>& tracks, int first, int last,
        int& frame, int& selectedTrack, int& selectedKey, const Rect& bounds)
{
    DrawList* draw = currentDrawList();
    if (!currentWindow() || !draw || last <= first || bounds.width < 180 || bounds.height < 48)
        return false;
    Rect area = contentRect(bounds);
    area.height -= 14;
    const Rect clip = intersect(area, contentClip());
    const Rect ruler(area.x + 120, area.y, area.width - 126, 24);
    if (ruler.width <= 0.0f) return false; // nothing to lay out: the time maths divides by it
    const WidgetId viewId = makeWidgetId(idText);
    if (!timeViews_.find(viewId)) timeViews_.put(viewId, TimeView());
    TimeView& view = *timeViews_.find(viewId);
    updateTimeView(viewId, area, ruler, view);
    const auto xAt = [&](int f)
    {
        return ruler.x + ((static_cast<double>(f) - first) / (static_cast<double>(last) - first) -
                                 view.offset) *
                                 ruler.width * view.zoom;
    };
    const auto frameAt = [&](float x)
    {
        return static_cast<int>(
                clamp(roundf(first + ((x - ruler.x) / (ruler.width * view.zoom) + view.offset) *
                                             (static_cast<double>(last) - first)),
                        first, last));
    };
    const WidgetId id = makeWidgetId(idText);
    const auto left = buttonIndex(PointerButton::Left), right = buttonIndex(PointerButton::Right);
    bool changed = false;
    if (activeWidget_ == InvalidWidgetId &&
            (itemPressedIn(clip, left) || itemPressedIn(clip, right)))
    {
        const bool remove = pointer_.pressed[right];
        const Vec2 p = pointer_.pressedPosition[remove ? right : left];
        if (contains(clip, p) && contains(ruler, p) && !remove)
        {
            frame = frameAt(p.x);
            selectedTrack = -1;
            selectedKey = -1;
            activeWidget_ = id;
        }
        else if (contains(clip, p) && p.x >= ruler.x && p.y >= ruler.bottom())
        {
            const int row = static_cast<int>((p.y - ruler.bottom()) / 24);
            if (row < static_cast<int>(tracks.size()))
            {
                auto& keys = tracks[row].keys;
                int hit = -1;
                for (int k = 0; k < static_cast<int>(keys.size()); ++k)
                    if (fabs(static_cast<double>(p.x) - xAt(keys[k])) <= 7.0)
                    {
                        hit = k;
                        break;
                    }
                if (remove && hit >= 0)
                {
                    keys.erase(keys.begin() + hit);
                    selectedKey = -1;
                    changed = true;
                }
                else if (!remove)
                {
                    if (hit < 0)
                    {
                        keys.push_back(frameAt(p.x));
                        hit = static_cast<int>(keys.size()) - 1;
                        changed = true;
                    }
                    selectedTrack = row;
                    selectedKey = hit;
                    activeWidget_ = id;
                }
            }
        }
    }
    if (activeWidget_ == id)
    {
        const int next = frameAt(
                pointer_.released[left] ? pointer_.releasedPosition[left].x : pointer_.position.x);
        if (selectedTrack >= 0 && selectedTrack < static_cast<int>(tracks.size()) &&
                selectedKey >= 0 &&
                selectedKey < static_cast<int>(tracks[selectedTrack].keys.size()))
        {
            int& key = tracks[selectedTrack].keys[selectedKey];
            changed = changed || key != next;
            key = next;
        }
        else
        {
            changed = changed || frame != next;
            frame = next;
        }
        if (pointer_.released[left]) activeWidget_ = InvalidWidgetId;
    }
    draw->addRectFilled(area, theme_.inputBg, clip);
    const Rect timeClip = intersect(clip, Rect(ruler.x, area.y, ruler.width, area.height));
    drawTimeRuler(area, ruler, view, first, static_cast<double>(last) - first);
    for (int row = 0; row < static_cast<int>(tracks.size()); ++row)
    {
        const float y = ruler.bottom() + row * 24;
        if (y >= area.bottom()) break;
        drawText(*draw, theme_.font, tracks[row].label, Vec2(area.x + 4, y + 4),
                scaledFontSize() * .8f, theme_.labelText, intersect(clip, Rect(area.x, y, 116, 24)));
        for (int k = 0; k < static_cast<int>(tracks[row].keys.size()); ++k)
        {
            const float x = xAt(tracks[row].keys[k]), cy = y + 12;
            const Vec2 diamond[] = { Vec2(x, cy - 5), Vec2(x + 5, cy), Vec2(x, cy + 5),
                Vec2(x - 5, cy) };
            draw->addPolygonFilled(Span<const Vec2>(diamond),
                    row == selectedTrack && k == selectedKey ? theme_.focusColor
                                                             : theme_.dialogBtnPrimary,
                    timeClip);
        }
    }
    draw->addLine(Vec2(xAt(frame), area.y), Vec2(xAt(frame), area.bottom()), theme_.focusColor,
            timeClip, 2);
    draw->addRect(area, theme_.inputBorderHover, clip);
    drawTimeView(area, ruler, view);
    if (changed) item_.edited = true;
    return changed;
}

void Context::image(TextureId texture, const Rect& bounds, const Vec2& uvMin, const Vec2& uvMax,
        const Color& tint)
{
    if (!currentWindow() || texture.value == 0u) return;

    DrawList* drawList = currentDrawList();
    if (!drawList) return;

    const Rect rect = contentRect(bounds);
    drawList->addImage(texture, rect, uvMin, uvMax, tint, contentClip());
}

void Context::image(TextureId texture, const Rect& bounds, const Vec2& uvMin, const Vec2& uvMax,
        const Color& tint, const Color& background)
{
    if (!currentWindow() || texture.value == 0u) return;
    DrawList* drawList = currentDrawList();
    if (drawList && background.a != 0u)
        drawList->addRectFilled(contentRect(bounds), background, contentClip());
    image(texture, bounds, uvMin, uvMax, tint);
}

bool Context::imageButton(StringView labelText, TextureId texture, const Rect& bounds,
        const Vec2& uvMin, const Vec2& uvMax, const Color& tint)
{
    return imageButtonImpl(labelText, texture, bounds, uvMin, uvMax, tint, nullptr);
}

bool Context::imageButton(StringView labelText, TextureId texture, const Rect& bounds,
        const Vec2& uvMin, const Vec2& uvMax, const Color& tint, const Color& background)
{
    return imageButtonImpl(labelText, texture, bounds, uvMin, uvMax, tint, &background);
}

bool Context::imageButtonImpl(StringView labelText, TextureId texture, const Rect& bounds,
        const Vec2& uvMin, const Vec2& uvMax, const Color& tint, const Color* background)
{
    WindowState* window = currentWindow();
    if (!window || texture.value == 0u) return false;

    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList || rect.width <= 0.0f || rect.height <= 0.0f) return false;

    const WidgetId id = makeWidgetId(labelText);
    const bool hovered = itemHovered(rect, clip, id);
    const bool clicked = itemClicked(rect, clip, id);
    const float inset = rect.width < rect.height ? rect.width * 0.08f : rect.height * 0.08f;
    const Rect imageRect(rect.x + inset, rect.y + inset, rect.width - inset * 2.0f,
            rect.height - inset * 2.0f);
    drawList->addRectFilled(rect,
            background ? *background
                       : hovered ? theme_.buttonHovered : theme_.buttonBackground,
            clip);
    drawList->addImage(texture, imageRect, uvMin, uvMax, tint, clip);
    if (hovered) drawList->addRectFilled(imageRect, Color(255u, 255u, 255u, 24u), clip);
    return clicked;
}

bool Context::smallImageButton(StringView labelText, TextureId texture, const Rect& bounds,
        const Vec2& uvMin, const Vec2& uvMax, const Color& tint)
{
    WindowState* window = currentWindow();
    if (!window || texture.value == 0u) return false;
    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList || rect.width <= 0.0f || rect.height <= 0.0f) return false;
    const WidgetId id = combineIds(makeWidgetId(labelText), 0x534d414c4c494d47ull);
    const bool hovered = itemHovered(rect, clip, id);
    const bool clicked = itemClicked(rect, clip, id);
    const float inset = rect.width < rect.height ? rect.width * 0.16f : rect.height * 0.16f;
    const Rect imageRect(rect.x + inset, rect.y + inset, rect.width - inset * 2.0f,
            rect.height - inset * 2.0f);
    drawList->addRectFilled(rect, hovered ? theme_.buttonHovered : theme_.buttonBackground, clip);
    drawList->addImage(texture, imageRect, uvMin, uvMax, tint, clip);
    if (hovered) drawList->addRect(imageRect, theme_.focusColor, clip);
    return clicked;
}

bool Context::invisibleButton(StringView idText, const Rect& bounds)
{
    WindowState* window = currentWindow();
    if (!window) return false;
    const Rect rect = contentRect(bounds);
    const WidgetId id = combineIds(makeWidgetId(idText), 0x494e56495349424cull);
    return itemClicked(rect, contentClip(), id);
}

bool Context::isHovered(StringView idText, const Rect& bounds)
{
    if (!currentWindow()) return false;
    const Rect rect = contentRect(bounds);
    const WidgetId id = combineIds(makeWidgetId(idText), 0x494e56495349424cull);
    if (debug_) debug_->query = true;
    const bool hovered = itemHovered(rect, contentClip(), id);
    if (debug_) debug_->query = false;
    return hovered;
}

bool Context::isClicked(StringView idText, const Rect& bounds)
{
    if (debug_) debug_->query = true;
    const bool clicked = invisibleButton(idText, bounds);
    if (debug_) debug_->query = false;
    return clicked;
}

void Context::drawRectFilled(const Rect& bounds, const Color& color)
{
    DrawList* drawList = currentDrawList();
    if (drawList) drawList->addRectFilled(contentRect(bounds), color, contentClip());
}

void Context::drawRect(const Rect& bounds, const Color& color, float thickness)
{
    DrawList* drawList = currentDrawList();
    if (drawList && thickness > 0.0f)
        drawList->addRect(contentRect(bounds), color, contentClip(), thickness);
}

void Context::drawLine(const Vec2& from, const Vec2& to, const Color& color, float thickness)
{
    DrawList* drawList = currentDrawList();
    if (!drawList || thickness <= 0.0f) return;
    const Rect origin = contentRect(Rect());
    drawList->addLine(Vec2(origin.x + from.x, origin.y + from.y),
            Vec2(origin.x + to.x, origin.y + to.y), color, contentClip(), thickness);
}

void Context::drawArc(const Vec2& center, float radius, float fromRadians, float toRadians,
        const Color& color, float thickness)
{
    DrawList* drawList = currentDrawList();
    if (!drawList) return;
    const Rect origin = contentRect(Rect());
    drawList->addArc(Vec2(origin.x + center.x, origin.y + center.y), radius, fromRadians, toRadians,
            color, contentClip(), thickness);
}

void Context::drawPolygonFilled(Span<const Vec2> points, const Color& color)
{
    DrawList* drawList = currentDrawList();
    if (!drawList || points.size() < 3u) return;
    ct::Vector<Vec2> absolute;
    for (size_t i = 0u; i < points.size(); ++i)
    {
        const Rect placed = contentRect(Rect(points[i].x, points[i].y, 0.0f, 0.0f));
        absolute.push_back(Vec2(placed.x, placed.y));
    }
    drawList->addPolygonFilled(Span<const Vec2>(absolute.data(), absolute.size()), color,
            contentClip());
}

void Context::drawRectFilledRounded(const Rect& bounds, float radius, const Color& color)
{
    DrawList* drawList = currentDrawList();
    if (!drawList) return;
    drawList->addRectFilledRounded(contentRect(bounds), radius, color, contentClip());
}

void Context::drawRectRounded(const Rect& bounds, float radius, const Color& color, float thickness)
{
    DrawList* drawList = currentDrawList();
    if (!drawList) return;
    drawList->addRectRounded(contentRect(bounds), radius, color, contentClip(), thickness);
}

void Context::drawCircleFilled(const Vec2& center, float radius, const Color& color)
{
    DrawList* drawList = currentDrawList();
    if (!drawList || radius <= 0.0f) return;
    const Rect origin = contentRect(Rect());
    drawList->addCircleFilled(Vec2(origin.x + center.x, origin.y + center.y), radius, color,
            contentClip());
}

void Context::progressBar(float value, float maximum, const Rect& bounds, StringView overlay)
{
    if (!currentWindow()) return;

    DrawList* drawList = currentDrawList();
    if (!drawList) return;

    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    if (!logOut_ && outOfView(rect, clip)) return;
    drawList->addRectFilledRounded(rect, theme_.borderRadius, theme_.progressBackground, clip);

    if (value < 0.0f)
    {
        // Indeterminada: uma faixa de 20% da largura entra pela esquerda e sai
        // pela direita com o tempo do contexto, metade da volta por segundo.
        const float band = 0.2f;
        float start = static_cast<float>(fmod(elapsedSeconds_ * 0.5, 1.0)) * (1.0f + band) - band;
        float end = start + band;
        start = clamp(start, 0.0f, 1.0f);
        end = clamp(end, 0.0f, 1.0f);
        if (end > start)
            drawList->addRectFilledRounded(Rect(rect.x + rect.width * start, rect.y,
                                                   rect.width * (end - start), rect.height),
                    theme_.borderRadius, theme_.progressFilled, clip);
    }
    else
    {
        const float normalized = maximum > 0.0f ? clamp(value / maximum, 0.0f, 1.0f) : 0.0f;
        if (normalized > 0.0f)
            drawList->addRectFilledRounded(
                    Rect(rect.x, rect.y, rect.width * normalized, rect.height), theme_.borderRadius,
                    theme_.progressFilled, clip);
    }

    if (overlay.size() > 0u)
    {
        const TextMetrics metrics = measureText(theme_.font, overlay, scaledFontSize());
        drawText(*drawList, theme_.font, overlay,
                Vec2(rect.x + (rect.width - metrics.width) * 0.5f,
                        rect.y + (rect.height - metrics.height) * 0.5f),
                scaledFontSize(), theme_.progressText, clip);
    }
}

// Where a sample sits between the bottom (0) and the top (1) of the plot; a NaN
// (also inf times a zero scale) sits at the bottom.
static float plotFraction(float value, float scaleMin, float inverseScale)
{
    const float fraction = (value - scaleMin) * inverseScale;
    if (!(fraction == fraction)) return 0.0f;
    return fraction < 0.0f ? 0.0f : (fraction > 1.0f ? 1.0f : fraction);
}

int Context::plotImpl(bool histogram, StringView labelText, const PlotSource& values, int count,
        const Rect& bounds, int offset, StringView overlay, float scaleMin, float scaleMax)
{
    DrawList* drawList = currentDrawList();
    const StringView text = visibleLabel(labelText);
    if (!currentWindow() || !drawList || (values.values == nullptr && values.getter == nullptr) ||
            count <= 0 || bounds.width <= 0.0f || bounds.height <= 0.0f)
        return -1;

    // O offset e o indice da amostra mais antiga: aceita-se fora do intervalo
    // (negativo, ou maior que a serie) e normaliza-se aqui, para o resto da conta
    // ser uma soma com resto sempre valido.
    offset %= count;
    if (offset < 0) offset += count;

    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    drawList->addRectFilledRounded(rect, theme_.borderRadius, theme_.plotBackground, clip);

    const Rect inner(rect.x + theme_.padding, rect.y + theme_.padding,
            rect.width - theme_.padding * 2.0f, rect.height - theme_.padding * 2.0f);
    const WidgetId id = makeWidgetId(labelText);
    const bool hovered = itemHovered(rect, clip, id);

    // Uma serie de linhas precisa de duas amostras para ter um segmento; com
    // menos do que isso fica so o fundo (e a legenda).
    const int sampleCount = histogram ? count : count - 1;
    int hoveredIndex = -1;
    if (sampleCount >= 1 && inner.width > 0.0f && inner.height > 0.0f)
    {
        bool autoMin = scaleMin == PlotAutoScale;
        bool autoMax = scaleMax == PlotAutoScale;
        if (!autoMin && !autoMax && scaleMax <= scaleMin) autoMin = autoMax = true;
        if (autoMin || autoMax)
        {
            bool seen = false;
            float low = 0.0f;
            float high = 0.0f;
            for (int i = 0; i < count; ++i)
            {
                const float value = values.at(i);
                // NaN and the infinities stay out of the scale (inf - inf is NaN).
                if (!(value - value == 0.0f)) continue;
                if (!seen)
                {
                    low = value;
                    high = value;
                    seen = true;
                }
                else
                {
                    low = value < low ? value : low;
                    high = value > high ? value : high;
                }
            }
            if (autoMin) scaleMin = low;
            if (autoMax) scaleMax = high;
        }
        const float inverseScale = scaleMax > scaleMin ? 1.0f / (scaleMax - scaleMin) : 0.0f;
        // Onde cai o valor zero: as barras nascem ai. Com a escala toda do lado
        // negativo a linha do zero e o topo, senao a base.
        float zeroY = inner.bottom();
        if (scaleMin < 0.0f)
            zeroY = scaleMax > 0.0f
                            ? inner.bottom() - (0.0f - scaleMin) * inverseScale * inner.height
                            : inner.y;

        // Uma coluna por pixel chega: com mais amostras do que isso, a geometria
        // extra nao muda nada no ecra.
        int columns = static_cast<int>(inner.width);
        if (columns > sampleCount) columns = sampleCount;
        if (columns < 1) columns = 1;

        int hoveredColumn = -1;
        if (hovered)
        {
            // pointer_.position e absoluto, como o rect e o clip acima.
            if (contains(inner, pointer_.position))
            {
                const float t = clamp((pointer_.position.x - inner.x) / inner.width, 0.0f, 0.9999f);
                hoveredColumn = static_cast<int>(t * static_cast<float>(columns));
                if (hoveredColumn >= columns) hoveredColumn = columns - 1;
            }
        }

        const Color base = histogram ? theme_.plotHistogram : theme_.plotLines;
        // Walks column * sampleCount / columns, plus the offset, without dividing.
        const int sampleStep = sampleCount / columns;
        const int sampleRest = sampleCount % columns;
        int sample = offset;
        int rest = 0;
        const auto nextSample = [&]()
        {
            sample += sampleStep;
            rest += sampleRest;
            if (rest >= columns)
            {
                rest -= columns;
                ++sample;
            }
            if (sample >= count) sample -= count;
        };
        // Uma primitiva para a série inteira: pontos para a linha (uma fita por
        // cima de tudo, sem nós sobrepostos), rectângulos para o histograma. A
        // amostra sob o ponteiro é desenhada por cima, em vez de partir a série
        // em três pedaços.
        if (histogram)
        {
            plotBars_.clear();
            plotBars_.reserve(static_cast<size_t>(columns));
            float left = inner.x;
            for (int column = 0; column < columns; ++column)
            {
                const float value = values.at(sample);
                nextSample();
                const float y =
                        inner.bottom() - plotFraction(value, scaleMin, inverseScale) * inner.height;
                const float edge = inner.x + inner.width * static_cast<float>(column + 1) /
                                                     static_cast<float>(columns);
                float right = edge;
                // Abaixo de dois pixeis o rect vira uma linha com alpha somado;
                // recua-se o lado direito como faz o ImGui.
                if (right >= left + 2.0f) right -= 1.0f;
                const float top = y < zeroY ? y : zeroY;
                const float bottom = y < zeroY ? zeroY : y;
                plotBars_.push_back(Rect(left, top, right - left, bottom - top));
                left = edge;
            }
            drawList->addRectFilledBatch(Span<const Rect>(plotBars_.data(), plotBars_.size()), base,
                    clip);
            if (hoveredColumn >= 0 && hoveredColumn < static_cast<int>(plotBars_.size()))
                drawList->addRectFilled(plotBars_[static_cast<size_t>(hoveredColumn)],
                        theme_.focusColor, clip);
        }
        else
        {
            plotPoints_.clear();
            plotPoints_.reserve(static_cast<size_t>(columns) + 1u);
            for (int column = 0; column <= columns; ++column)
            {
                const float value = values.at(sample);
                nextSample();
                const float y =
                        inner.bottom() - plotFraction(value, scaleMin, inverseScale) * inner.height;
                const float x = inner.x + inner.width * static_cast<float>(column) /
                                                  static_cast<float>(columns);
                plotPoints_.push_back(Vec2(x, y));
            }
            drawList->addPolyline(Span<const Vec2>(plotPoints_.data(), plotPoints_.size()), base,
                    clip);
            if (hoveredColumn >= 0 && hoveredColumn + 1 < static_cast<int>(plotPoints_.size()))
            {
                drawList->addPolyline(Span<const Vec2>(plotPoints_.data() + hoveredColumn, 2u),
                        theme_.focusColor, clip);
            }
        }

        if (hoveredColumn >= 0)
            hoveredIndex =
                    static_cast<int>(static_cast<int64_t>(hoveredColumn) * sampleCount / columns);

        if (hoveredIndex >= 0)
        {
            char text[64];
            const int written = snprintf(text, sizeof(text), "%d: %.4g", hoveredIndex,
                    static_cast<double>(values.at((offset + hoveredIndex) % count)));
            if (written > 0) tooltip(StringView(text, static_cast<StringView::size_type>(written)));
        }
    }

    if (overlay.size() > 0u)
    {
        const TextMetrics metrics = measureText(theme_.font, overlay, scaledFontSize());
        drawText(*drawList, theme_.font, overlay,
                Vec2(rect.x + (rect.width - metrics.width) * 0.5f, rect.y + theme_.padding),
                scaledFontSize(), theme_.textColor, clip);
    }

    if (labelText.size() > 0u)
    {
        const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
        drawText(*drawList, theme_.font, text,
                Vec2(rect.x + rect.width + theme_.padding,
                        rect.y + (rect.height - metrics.height) * 0.5f),
                scaledFontSize(), theme_.labelText, clip);
    }
    return hoveredIndex;
}

int Context::plotLines(StringView label, const float* values, int count, const Rect& bounds,
        int offset, StringView overlay, float scaleMin, float scaleMax, int stride)
{
    PlotSource source;
    source.values = values;
    source.stride = stride;
    return plotImpl(false, label, source, count, bounds, offset, overlay, scaleMin, scaleMax);
}

int Context::plotHistogram(StringView label, const float* values, int count, const Rect& bounds,
        int offset, StringView overlay, float scaleMin, float scaleMax, int stride)
{
    PlotSource source;
    source.values = values;
    source.stride = stride;
    return plotImpl(true, label, source, count, bounds, offset, overlay, scaleMin, scaleMax);
}

int Context::plotLines(StringView label, PlotGetter getter, void* user, int count,
        const Rect& bounds, int offset, StringView overlay, float scaleMin, float scaleMax)
{
    PlotSource source;
    source.getter = getter;
    source.user = user;
    return plotImpl(false, label, source, count, bounds, offset, overlay, scaleMin, scaleMax);
}

int Context::plotHistogram(StringView label, PlotGetter getter, void* user, int count,
        const Rect& bounds, int offset, StringView overlay, float scaleMin, float scaleMax)
{
    PlotSource source;
    source.getter = getter;
    source.user = user;
    return plotImpl(true, label, source, count, bounds, offset, overlay, scaleMin, scaleMax);
}

MessageBoxResult Context::messageBox(StringView title, StringView message, bool& open,
        bool showCancel)
{
    MessageBoxOptions options;
    options.showCancel = showCancel;
    return messageBox(title, message, open, options);
}

MessageBoxResult Context::messageBox(StringView title, StringView message, bool& open,
        const MessageBoxOptions& options)
{
    const WidgetId id = combineIds(hashText(title), hashText(message));
    if (!open || !enabled_)
    {
        if (activeModal_ == id) activeModal_ = InvalidWidgetId;
        return MessageBoxResult::None;
    }

    // On screen since an earlier frame: only then may Enter accept it, so
    // the Enter that opened it (on a focused button) cannot also close it.
    const bool shownLastFrame = activeModal_ == id && activeModalFrame_ + 1u == frameNumber_;
    activeModal_ = id;
    activeModalFrame_ = frameNumber_;
    const Rect viewport(0.0f, 0.0f, frame_.displaySize.x, frame_.displaySize.y);
    const TextMetrics titleMetrics = measureText(theme_.font, title, scaledFontSize());
    const TextMetrics messageMetrics = measureText(theme_.font, message, scaledFontSize());
    const float padding = theme_.windowPadding * 2.0f;
    const float desiredWidth = messageMetrics.width + padding;
    const float width = desiredWidth < 300.0f
                                ? 300.0f
                                : (desiredWidth > viewport.width - 24.0f ? viewport.width - 24.0f
                                                                         : desiredWidth);
    // The buttons hold text, so they widen with a larger font and the box with them.
    const float buttonWidth = fontScale_ > 1.0f ? 80.0f * fontScale_ : 80.0f;
    const float buttons = 1.0f + (options.showCancel ? 1.0f : 0.0f) + (options.showDiscard ? 1.0f : 0.0f);
    const float buttonsWidth = buttons * (buttonWidth + theme_.itemSpacing) + padding;
    const float boxWidth = fontScale_ > 1.0f && width < buttonsWidth ? buttonsWidth : width;
    const bool inputMode = options.kind == MessageBoxKind::Input && options.inputValue;
    const float inputHeight = inputMode ? scaledWidgetHeight() + theme_.itemSpacing : 0.0f;
    const float height = titleMetrics.height + messageMetrics.height + inputHeight +
                         scaledWidgetHeight() + padding * 2.0f + theme_.itemSpacing * 2.0f;
    const Rect dialog((viewport.width - boxWidth) * 0.5f, (viewport.height - height) * 0.5f,
            boxWidth > 0.0f ? boxWidth : 0.0f, height > 0.0f ? height : 0.0f);
    const Rect titleBar(dialog.x, dialog.y, dialog.width,
            titleMetrics.height + theme_.windowPadding * 1.5f);
    const float buttonY = dialog.y + dialog.height - theme_.windowPadding - scaledWidgetHeight();
    const Rect acceptButton(dialog.x + dialog.width - theme_.windowPadding - buttonWidth, buttonY,
            buttonWidth, scaledWidgetHeight());
    const Rect cancelButton(acceptButton.x - theme_.itemSpacing - buttonWidth, buttonY, buttonWidth,
            scaledWidgetHeight());
    const Rect discardButton(cancelButton.x - theme_.itemSpacing - buttonWidth, buttonY,
            buttonWidth, scaledWidgetHeight());
    const WidgetId discardId = combineIds(id, 0x44495343415244ull);
    const Rect inputRect(dialog.x + theme_.windowPadding,
            titleBar.y + titleBar.height + messageMetrics.height + theme_.itemSpacing * 2.0f,
            dialog.width - theme_.windowPadding * 2.0f, scaledWidgetHeight());
    const WidgetId acceptId = combineIds(id, 0x4f4bull);
    const WidgetId cancelId = combineIds(id, 0x43414e43454cull);
    const uint32_t left = buttonIndex(PointerButton::Left);
    const bool hoveredAccept = contains(acceptButton, pointer_.position);
    const bool hoveredCancel = options.showCancel && contains(cancelButton, pointer_.position);
    if (pointer_.pressed[left] && activeWidget_ == InvalidWidgetId)
    {
        if (contains(acceptButton, pointer_.pressedPosition[left])) activeWidget_ = acceptId;
        else if (options.showCancel && contains(cancelButton, pointer_.pressedPosition[left]))
            activeWidget_ = cancelId;
        else if (options.showDiscard && contains(discardButton, pointer_.pressedPosition[left]))
            activeWidget_ = discardId;
    }

    MessageBoxResult result = MessageBoxResult::None;
    if (pointer_.released[left] && activeWidget_ == discardId)
    {
        if (contains(discardButton, pointer_.releasedPosition[left]))
        {
            open = false;
            activeModal_ = InvalidWidgetId;
            result = MessageBoxResult::Discarded;
        }
        activeWidget_ = InvalidWidgetId;
    }
    if (escapePressed_ && options.showCancel)
    {
        open = false;
        activeModal_ = InvalidWidgetId;
        activeWidget_ = InvalidWidgetId;
        result = MessageBoxResult::Cancelled;
        escapePressed_ = false;
    }
    if (enterPressed_ && shownLastFrame && open)
    {
        open = false;
        activeModal_ = InvalidWidgetId;
        result = MessageBoxResult::Accepted;
        enterPressed_ = false;
    }
    if (pointer_.released[left] && activeWidget_ == acceptId)
    {
        if (contains(acceptButton, pointer_.releasedPosition[left]))
        {
            open = false;
            activeModal_ = InvalidWidgetId;
            result = MessageBoxResult::Accepted;
        }
        activeWidget_ = InvalidWidgetId;
    }
    else if (pointer_.released[left] && activeWidget_ == cancelId)
    {
        if (contains(cancelButton, pointer_.releasedPosition[left]))
        {
            open = false;
            activeModal_ = InvalidWidgetId;
            result = MessageBoxResult::Cancelled;
        }
        activeWidget_ = InvalidWidgetId;
    }

    if (inputMode)
    {
        String& input = *options.inputValue;
        const WidgetId inputId = combineIds(id, 0x494e505554ull);
        if (textInputWidget_ != inputId) textCursor_ = input.size();
        textInputWidget_ = inputId;
        wantsKeyboard_ = true;
        wantsTextInput_ = true;
        editTextBuffer(input, textCursor_, false);
    }

    Color kindColor = theme_.dialogBtnPrimary;
    StringView kindText("i");
    if (options.kind == MessageBoxKind::Warning)
    {
        kindColor = theme_.msgBoxWarning;
        kindText = StringView("!");
    }
    else if (options.kind == MessageBoxKind::Error)
    {
        kindColor = theme_.dialogBtnDanger;
        kindText = StringView("x");
    }
    else if (options.kind == MessageBoxKind::Input)
    {
        kindColor = theme_.msgBoxQuestion;
        kindText = StringView(">");
    }

    modalDrawList_.addRectFilled(viewport, theme_.dialogScrim, viewport);
    modalDrawList_.addRectFilled(dialog, theme_.dialogBg, viewport);
    modalDrawList_.addRect(dialog, theme_.dialogBorder, viewport);
    modalDrawList_.addRectFilled(titleBar, theme_.floatTitleBg, viewport);
    modalDrawList_.addRectFilled(Rect(dialog.x, dialog.y, 4.0f, dialog.height), kindColor,
            viewport);
    modalDrawList_.addCircleFilled(
            Vec2(dialog.x + theme_.windowPadding * 1.5f, titleBar.y + titleBar.height * 0.5f),
            scaledFontSize() * 0.42f, kindColor, viewport);
    const TextMetrics kindMetrics = measureText(theme_.font, kindText, scaledFontSize() * 0.75f);
    drawText(modalDrawList_, theme_.font, kindText,
            Vec2(dialog.x + theme_.windowPadding * 1.5f - kindMetrics.width * 0.5f,
                    titleBar.y + (titleBar.height - kindMetrics.height) * 0.5f),
            scaledFontSize() * 0.75f, theme_.buttonText, viewport);
    drawText(modalDrawList_, theme_.font, title,
            Vec2(titleBar.x + theme_.windowPadding * 3.0f,
                    titleBar.y + theme_.windowPadding * 0.5f),
            scaledFontSize(), theme_.dialogTitleText, viewport);
    drawText(modalDrawList_, theme_.font, message,
            Vec2(dialog.x + theme_.windowPadding,
                    titleBar.y + titleBar.height + theme_.itemSpacing),
            scaledFontSize(), theme_.dialogText, viewport);
    if (inputMode)
    {
        String& input = *options.inputValue;
        modalDrawList_.addRectFilled(inputRect, theme_.inputBg, viewport);
        modalDrawList_.addRect(inputRect, theme_.inputBorderHover, viewport);
        const float leftPadding = theme_.textEditPadding;
        const StringView prefix(input.data(), textCursor_);
        const TextMetrics allMetrics = measureText(theme_.font, input, scaledFontSize());
        const TextMetrics prefixMetrics = measureText(theme_.font, prefix, scaledFontSize());
        const float available = inputRect.width - leftPadding * 2.0f;
        float horizontalOffset = allMetrics.width > available ? available - allMetrics.width : 0.0f;
        if (prefixMetrics.width + horizontalOffset < 0.0f) horizontalOffset = -prefixMetrics.width;
        else if (prefixMetrics.width + horizontalOffset > available)
            horizontalOffset = available - prefixMetrics.width;
        const Rect inputClip(inputRect.x + leftPadding, inputRect.y + leftPadding, available,
                inputRect.height - leftPadding * 2.0f);
        const Vec2 inputTextPosition(inputRect.x + leftPadding + horizontalOffset,
                inputRect.y + (inputRect.height - allMetrics.height) * 0.5f);
        drawText(modalDrawList_, theme_.font, input, inputTextPosition, scaledFontSize(),
                theme_.buttonText, inputClip);
        modalDrawList_.addRectFilled(Rect(inputTextPosition.x + prefixMetrics.width,
                                             inputRect.y + 5.0f, 1.0f, inputRect.height - 10.0f),
                theme_.buttonText, inputClip);
    }
    modalDrawList_.addRectFilled(acceptButton,
            hoveredAccept ? theme_.dialogBtnHover : theme_.dialogBtnBg, viewport);
    modalDrawList_.addRect(acceptButton, theme_.dialogBorder, viewport);
    if (options.showDiscard)
    {
        const bool hoveredDiscard = contains(discardButton, pointer_.position);
        modalDrawList_.addRectFilled(discardButton,
                hoveredDiscard ? theme_.dialogBtnHover : theme_.dialogBtnBg, viewport);
        modalDrawList_.addRect(discardButton, theme_.dialogBorder, viewport);
        const TextMetrics discardMetrics = measureText(theme_.font, "Discard", scaledFontSize());
        drawText(modalDrawList_, theme_.font, "Discard",
                Vec2(discardButton.x + (discardButton.width - discardMetrics.width) * 0.5f,
                        discardButton.y + (discardButton.height - discardMetrics.height) * 0.5f),
                scaledFontSize(), theme_.buttonText, discardButton);
    }
    const StringView acceptText(options.acceptLabel);
    const TextMetrics acceptMetrics = measureText(theme_.font, acceptText, scaledFontSize());
    drawText(modalDrawList_, theme_.font, acceptText,
            Vec2(acceptButton.x + (acceptButton.width - acceptMetrics.width) * 0.5f,
                    acceptButton.y + (acceptButton.height - acceptMetrics.height) * 0.5f),
            scaledFontSize(), theme_.buttonText, viewport);
    if (options.showCancel)
    {
        modalDrawList_.addRectFilled(cancelButton,
                hoveredCancel ? theme_.dialogBtnHover : theme_.dialogBtnBg, viewport);
        modalDrawList_.addRect(cancelButton, theme_.dialogBorder, viewport);
        const StringView cancelText(options.cancelLabel);
        const TextMetrics cancelMetrics = measureText(theme_.font, cancelText, scaledFontSize());
        drawText(modalDrawList_, theme_.font, cancelText,
                Vec2(cancelButton.x + (cancelButton.width - cancelMetrics.width) * 0.5f,
                        cancelButton.y + (cancelButton.height - cancelMetrics.height) * 0.5f),
                scaledFontSize(), theme_.buttonText, viewport);
    }
    return result;
}

void Context::showToast(StringView idText, StringView text, ToastPosition position, float duration)
{
    if (duration <= 0.0f || text.empty()) return;
    const WidgetId id = hashText(idText);
    ToastState* toast = nullptr;
    for (ct::Vector<ToastState>::size_type i = 0u; i < toasts_.size(); ++i)
        if (toasts_[i].id == id)
        {
            toast = &toasts_[i];
            break;
        }
    if (!toast)
    {
        toasts_.push_back(ToastState());
        toast = &toasts_.back();
        toast->id = id;
    }
    if (toast->text.size() != text.size() ||
            memcmp(toast->text.data(), text.data(), text.size()) != 0)
        toast->text = String(text.data(), text.size());
    toast->position = position;
    toast->remaining = duration;
    toast->duration = duration;
}

bool Context::beginDragSource(WidgetId source, WidgetId type, uint64_t data, StringView preview,
        const Rect& bounds, unsigned flags)
{
    WindowState* window = currentWindow();
    if (!window || source == InvalidWidgetId || type == InvalidWidgetId) return false;
    const Rect rect = contentRect(bounds);
    const Rect visible = intersect(rect, contentClip());
    const uint32_t left = buttonIndex(PointerButton::Left);
    const WidgetId widget = combineIds(makeWidgetId(StringView("drag source")), source);
    const bool ownerFree = activeWidget_ == InvalidWidgetId ||
                           (item_.id != InvalidWidgetId && activeWidget_ == item_.id);
    if (itemPressedIn(visible, left) && ownerFree)
    {
        dragDrop_.widget = widget;
        dragDrop_.payload.type = type;
        dragDrop_.payload.source = source;
        dragDrop_.payload.data = data;
        dragDrop_.preview = String(preview.data(), preview.size());
        dragDrop_.flags = flags;
        dragDrop_.pressedPosition = pointer_.pressedPosition[left];
        dragDrop_.armed = true;
        dragDrop_.active = false;
        dragDrop_.accepted = false;
    }

    if (dragDrop_.armed && dragDrop_.widget == widget)
    {
        dragDrop_.sourceFrame = frameNumber_;
        const float deltaX = pointer_.position.x - dragDrop_.pressedPosition.x;
        const float deltaY = pointer_.position.y - dragDrop_.pressedPosition.y;
        if (pointer_.down[left] && deltaX * deltaX + deltaY * deltaY >= dragThreshold_ * dragThreshold_)
            dragDrop_.active = true;
        return dragDrop_.active;
    }
    return false;
}

bool Context::acceptDragDropTarget(WidgetId acceptedType, const Rect& bounds,
        DragDropPayload& payload, unsigned flags)
{
    if (!dragDrop_.active || dragDrop_.payload.type != acceptedType) return false;
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    if (!window || !drawList) return false;
    const Rect rect = contentRect(bounds);
    const Rect visible = intersect(rect, contentClip());
    if (pointerOver(visible))
    {
        if ((flags & DragDropFlags::NoHighlight) == 0u)
            drawList->addRect(rect, theme_.dialogBtnPrimary, contentClip(), 2.0f);
        const bool delivered = pointer_.released[buttonIndex(PointerButton::Left)];
        if (delivered || (flags & DragDropFlags::AcceptBeforeDelivery) != 0u)
        {
            payload = dragDrop_.payload;
            payload.delivered = delivered;
            if (delivered) dragDrop_.accepted = true;
            return true;
        }
    }
    return false;
}

const DragDropPayload* Context::dragDropPayload() const
{
    return dragDrop_.active ? &dragDrop_.payload : nullptr;
}

void Context::cancelDragDrop()
{
    if (dragDrop_.armed && activeWidget_ == dragDrop_.widget) activeWidget_ = InvalidWidgetId;
    dragDrop_ = DragDropState();
}

bool Context::beginDragPreview()
{
    if (!currentWindow() || !dragDrop_.active || tooltipOpen_ || dragPreviewCustom_ ||
            (dragDrop_.flags & DragDropFlags::NoPreview) != 0u)
        return false;
    const float width = dragPreviewSize_.x + theme_.tooltipPadX * 2.0f;
    const float height = dragPreviewSize_.y + theme_.tooltipPadY * 2.0f;
    dragPreviewOpen_ = true;
    dragPreviewCustom_ = true;
    openTooltipContent(tooltipPlace(width, height));
    if (scopes_) openScope(ScopeDragPreview);
    return true;
}

void Context::endDragPreview()
{
    if (scopes_ && !closeScope(ScopeDragPreview)) return;
    if (!dragPreviewOpen_) return;
    dragPreviewSize_ = closeTooltipContent();
    dragPreviewOpen_ = false;
}

void Context::drawText(StringView text, const Vec2& position, const Color& color)
{
    WindowState* window = currentWindow();
    if (!window) return;
    DrawList* drawList = currentDrawList();
    if (!drawList) return;
    const Rect resolved = contentRect(Rect(position.x, position.y, 0.0f, 0.0f));
    drawText(*drawList, theme_.font, text, Vec2(resolved.x, resolved.y), scaledFontSize(), color,
            contentClip());
}

float Context::textWidth(StringView text) const
{
    return measureText(theme_.font, text, scaledFontSize()).width;
}

DrawList& Context::foregroundDrawList()
{
    return foregroundDrawList_;
}

void Context::drawText(DrawList& drawList, StringView text, const Vec2& position, float logicalSize,
        const Color& color, const Rect& clip)
{
    drawText(drawList, theme_.font, text, position,
            logicalSize > 0.0f ? logicalSize : scaledFontSize(), color, clip);
}

TextMetrics Context::textMetrics(StringView text, float logicalSize) const
{
    return measureText(theme_.font, text, logicalSize > 0.0f ? logicalSize : scaledFontSize());
}

void Context::label(StringView text, const Vec2& position)
{
    WindowState* window = currentWindow();
    if (!window) return;
    DrawList* drawList = currentDrawList();
    if (!drawList) return;
    const Rect resolved = contentRect(Rect(position.x, position.y, 0.0f, 0.0f));
    drawText(*drawList, theme_.font, text, Vec2(resolved.x, resolved.y), scaledFontSize(),
            theme_.labelText, contentClip());
}

bool Context::beginTooltip()
{
    WindowState* window = currentWindow();
    if (!window || tooltipOpen_) return false;
    // Só depois de o item que a pediu estar parado sob o ponteiro o tempo do
    // atraso - o mesmo relógio que o tooltip de uma linha usa.
    if (!tooltipWanted())
    {
        tooltipWidget_ = InvalidWidgetId;
        tooltipHoverSeconds_ = 0.0f;
        return false;
    }
    const float pointerDeltaX = pointer_.position.x - tooltipPointerPosition_.x;
    const float pointerDeltaY = pointer_.position.y - tooltipPointerPosition_.y;
    const bool moved = pointerDeltaX * pointerDeltaX + pointerDeltaY * pointerDeltaY > 1.0f;
    if (tooltipWidget_ != lastItemId_ || moved)
    {
        tooltipWidget_ = lastItemId_;
        tooltipHoverSeconds_ = 0.0f;
        tooltipPointerPosition_ = pointer_.position;
        return false;
    }
    tooltipHoverSeconds_ += frame_.deltaSeconds;
    if (tooltipHoverSeconds_ < tooltipDelayFor(lastItemId_)) return false;

    // A caixa é a medida do frame anterior: o tamanho do que a aplicação vai
    // submeter só se sabe depois de submeter, e o sítio tem de estar decidido
    // antes disso (é ele que fixa a posição das widgets lá dentro). No primeiro
    // frame fica um tamanho de recurso, e a partir daí a medida é a certa.
    const float width = tooltipSize_.x > 0.0f ? tooltipSize_.x + theme_.tooltipPadX * 2.0f : 180.0f;
    const float height = tooltipSize_.y > 0.0f ? tooltipSize_.y + theme_.tooltipPadY * 2.0f : 40.0f;
    openTooltipContent(tooltipPlace(width, height));
    tooltipFree_ = false;
    if (scopes_) openScope(ScopeTooltip);
    return true;
}

bool Context::beginTooltipAtPointer()
{
    return beginTooltipAt(tooltipPlace(freeTooltipSize_.x + theme_.tooltipPadX * 2.0f,
            freeTooltipSize_.y + theme_.tooltipPadY * 2.0f));
}

bool Context::beginTooltipAt(const Vec2& position)
{
    if (!currentWindow() || tooltipOpen_) return false;
    const float right = frame_.displaySize.x - freeTooltipSize_.x - theme_.tooltipPadX * 2.0f;
    const float bottom = frame_.displaySize.y - freeTooltipSize_.y - theme_.tooltipPadY * 2.0f;
    // A NaN goes to the corner.
    const float x = position.x > 0.0f ? fminf(position.x, larger(right, 0.0f)) : 0.0f;
    const float y = position.y > 0.0f ? fminf(position.y, larger(bottom, 0.0f)) : 0.0f;
    openTooltipContent(Vec2(x, y));
    tooltipFree_ = true;
    if (scopes_) openScope(ScopeTooltip);
    return true;
}

// Beside the pointer, on the other side of it near an edge of the screen
Vec2 Context::tooltipPlace(float width, float height) const
{
    float x = pointer_.position.x + 14.0f;
    float y = pointer_.position.y + 18.0f;
    if (x + width > frame_.displaySize.x) x = pointer_.position.x - width - 14.0f;
    if (y + height > frame_.displaySize.y) y = pointer_.position.y - height - 12.0f;
    if (x < 0.0f) x = 0.0f;
    if (y < 0.0f) y = 0.0f;
    return Vec2(x, y);
}

void Context::openTooltipContent(const Vec2& position)
{
    tooltipOrigin_ = position;
    tooltipLayout_ = layout_;
    layout_ = LayoutState();
    layout_.origin = Vec2(position.x + theme_.tooltipPadX, position.y + theme_.tooltipPadY);
    layout_.cursor = layout_.origin;
    layout_.baseOriginX = layout_.origin.x;
    tooltipChildDepth_ = childStack_.size();
    tooltipInTable_ = tableActive_;
    tooltipOpen_ = true;
}

void Context::endTooltip()
{
    if (scopes_ && !closeScope(ScopeTooltip)) return;
    if (!tooltipOpen_ || dragPreviewOpen_) return;
    (tooltipFree_ ? freeTooltipSize_ : tooltipSize_) = closeTooltipContent();
}

// Draws the box and gives the size of what was submitted
Vec2 Context::closeTooltipContent()
{
    const TextMetrics metrics = measureText(theme_.font, StringView("X"), scaledFontSize());
    const float lineHeight = metrics.height > 0.0f ? metrics.height : scaledFontSize();
    float width = 0.0f;
    float height = 0.0f;
    if (layout_.hasExtent)
    {
        // O maior item, não o último: um rótulo curto depois de uma tabela larga
        // não pode encolher a caixa.
        width = layout_.contentExtent.x - layout_.baseOriginX;
        height = layout_.contentExtent.y - layout_.origin.y;
    }
    if (width < 0.0f) width = 0.0f;
    if (height < lineHeight) height = lineHeight;

    const Rect box(tooltipOrigin_.x, tooltipOrigin_.y, width + theme_.tooltipPadX * 2.0f,
            height + theme_.tooltipPadY * 2.0f);
    const Rect viewport(0.0f, 0.0f, frame_.displaySize.x, frame_.displaySize.y);
    tooltipBoxDrawList_.addRectFilled(box, theme_.tooltipBg, viewport);
    tooltipBoxDrawList_.addRect(box, dragPreviewOpen_ ? theme_.dialogBtnPrimary : theme_.tooltipBorder, viewport);

    layout_ = tooltipLayout_;
    tooltipOpen_ = false;
    return Vec2(width, height);
}

void Context::tooltip(StringView text)
{
    WindowState* window = currentWindow();
    if (!window || !tooltipWanted() || text.empty()) return;

    const float pointerDeltaX = pointer_.position.x - tooltipPointerPosition_.x;
    const float pointerDeltaY = pointer_.position.y - tooltipPointerPosition_.y;
    const bool moved = pointerDeltaX * pointerDeltaX + pointerDeltaY * pointerDeltaY > 1.0f;
    if (tooltipWidget_ != lastItemId_ || moved)
    {
        tooltipWidget_ = lastItemId_;
        tooltipHoverSeconds_ = 0.0f;
        tooltipPointerPosition_ = pointer_.position;
        return;
    }
    tooltipHoverSeconds_ += frame_.deltaSeconds;
    if (tooltipHoverSeconds_ < tooltipDelayFor(lastItemId_)) return;

    const Rect viewport(0.0f, 0.0f, frame_.displaySize.x, frame_.displaySize.y);
    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    const float paddingX = theme_.tooltipPadX;
    const float paddingY = theme_.tooltipPadY;
    float x = pointer_.position.x + 14.0f;
    float y = pointer_.position.y + 18.0f;
    const float width = metrics.width + paddingX * 2.0f;
    const float height = metrics.height + paddingY * 2.0f;
    if (x + width > viewport.width) x = viewport.width - width;
    if (y + height > viewport.height) y = pointer_.position.y - height - 10.0f;
    if (x < 0.0f) x = 0.0f;
    if (y < 0.0f) y = 0.0f;
    const Rect bounds(x, y, width, height);
    tooltipBoxDrawList_.addRectFilled(bounds, theme_.tooltipBg, viewport);
    drawText(tooltipDrawList_, theme_.font, text, Vec2(x + paddingX, y + paddingY),
            scaledFontSize(), theme_.tooltipText, viewport);
}

bool Context::isWindowFocused() const
{
    return currentWindow_ != WindowHandle() && currentWindow_ == focusedWindow_;
}

bool Context::isWindowHovered() const
{
    if (currentWindow_ == WindowHandle()) return false;
    return currentWindow_ == windowAtPointer();
}

bool Context::isWindowAppearing() const
{
    const WindowState* window = currentWindow();
    return window != nullptr && window->appeared;
}

bool Context::isPointerDoubleClicked(PointerButton button) const
{
    return doubleClicked_[buttonIndex(button)];
}

void Context::setDoubleClickInterval(float seconds)
{
    doubleClickInterval_ = seconds > 0.0f ? seconds : 0.0f;
}

ContextConfig Context::config() const
{
    ContextConfig config;
    config.doubleClickTime = doubleClickInterval_;
    config.doubleClickDistance = doubleClickDistance_;
    config.dragThreshold = dragThreshold_;
    config.buttonRepeatDelay = buttonRepeatDelay_;
    config.buttonRepeatInterval = buttonRepeatInterval_;
    config.hoverDelay = hoverDelay_;
    config.tooltipDelay = tooltipDelay_;
    config.keyboardNavigation = navEnabled_;
    config.clickEffect = clickEffect_;
    config.clickEffectSeconds = clickEffectSeconds_;
    config.debugLog = debug_ != nullptr;
    config.disabledTooltips = disabledTooltips_;
    config.mouseInput = mouseInput_;
    config.keyboardInput = keyboardInput_;
    config.drawMouseCursor = drawCursor_;
    config.errorChecks = errorChecks_;
    config.windowStatePath = windowState_.path();
    return config;
}

void Context::setConfig(const ContextConfig& config)
{
    setDoubleClickInterval(config.doubleClickTime);
    setDoubleClickDistance(config.doubleClickDistance);
    dragThreshold_ = config.dragThreshold > 0.0f ? config.dragThreshold : 0.0f;
    buttonRepeatDelay_ = config.buttonRepeatDelay > 0.0f ? config.buttonRepeatDelay : 0.0f;
    buttonRepeatInterval_ =
            config.buttonRepeatInterval > 0.0f ? config.buttonRepeatInterval : 0.0f;
    setHoverDelay(config.hoverDelay);
    setTooltipDelay(config.tooltipDelay);
    setKeyboardNavigation(config.keyboardNavigation);
    setClickEffect(config.clickEffect, config.clickEffectSeconds);
    setDebugLog(config.debugLog);
    disabledTooltips_ = config.disabledTooltips;
    if (mouseInput_ && !config.mouseInput) dropPointer();
    if (keyboardInput_ && !config.keyboardInput) dropKeyboard();
    mouseInput_ = config.mouseInput;
    keyboardInput_ = config.keyboardInput;
    drawCursor_ = config.drawMouseCursor;
    errorChecks_ = config.errorChecks;
    if (!(config.windowStatePath == windowState_.path()))
        setWindowStatePath(config.windowStatePath);
}

void Context::setClickEffect(bool enabled, float seconds)
{
    clickEffect_ = enabled;
    clickEffectSeconds_ = seconds > 0.01f ? seconds : 0.01f;
    if (!enabled) clickRipples_.clear();
}

void Context::drawClickEffect()
{
    if (clickRipples_.empty()) return;
    const Rect clip(0.0f, 0.0f, frame_.displaySize.x, frame_.displaySize.y);
    ct::Vector<ClickRipple>::size_type kept = 0;
    for (ct::Vector<ClickRipple>::size_type i = 0; i < clickRipples_.size(); ++i)
    {
        const ClickRipple ripple = clickRipples_[i];
        const float age = static_cast<float>(elapsedSeconds_ - ripple.start);
        if (age >= clickEffectSeconds_) continue;
        clickRipples_[kept++] = ripple;
        const float t = age > 0.0f ? age / clickEffectSeconds_ : 0.0f;
        const float fade = 1.0f - t;
        const float open = 1.0f - fade * fade;
        const uint8_t red = ripple.button == 0u ? 255u : (ripple.button == 1u ? 64u : 96u);
        const uint8_t green = ripple.button == 0u ? 64u : (ripple.button == 1u ? 160u : 220u);
        const uint8_t blue = ripple.button == 0u ? 56u : (ripple.button == 1u ? 255u : 128u);
        const float radius = 8.0f + 26.0f * open;
        frameDrawList_.addCircleFilled(ripple.position, radius * 0.55f,
                Color(red, green, blue, static_cast<uint8_t>(170.0f * fade)), clip);
        frameDrawList_.addArc(ripple.position, radius, 0.0f, 6.2831853f,
                Color(red, green, blue, static_cast<uint8_t>(255.0f * fade)), clip, 3.0f);
    }
    clickRipples_.resize(kept);
}

void Context::setDoubleClickDistance(float pixels)
{
    doubleClickDistance_ = pixels > 0.0f ? pixels : 0.0f;
}

void Context::setTooltipDelay(float seconds)
{
    tooltipDelay_ = seconds > 0.0f ? seconds : 0.0f;
}

float Context::tooltipDelay() const
{
    return tooltipDelay_;
}

bool Context::arrowButton(StringView labelText, ArrowDirection direction, float size)
{
    const float side = size > 0.0f ? size : scaledWidgetHeight();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, side, side);
    const bool clicked = arrowButton(labelText, direction,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height));
    advanceLayout(bounds);
    if (clicked) item_.edited = true;
    return clicked;
}

bool Context::checkboxFlags(StringView labelText, unsigned& flags, unsigned flagValue)
{
    if (flagValue == 0u) return false;
    bool checked = (flags & flagValue) == flagValue;
    const bool changed = checkbox(labelText, checked);
    if (!changed) return false;
    if (checked) flags |= flagValue;
    else
        flags &= ~flagValue;
    return true;
}

bool Context::button(StringView labelText)
{
    const TextMetrics metrics = measureText(theme_.font, visibleLabel(labelText), scaledFontSize());
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, autoButtonWidth(metrics),
            scaledWidgetHeight());
    const bool clicked = buttonImpl(labelText,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            metrics);
    advanceLayout(bounds);
    return clicked;
}

bool Context::smallButton(StringView labelText)
{
    const float fontSize = scaledFontSize() * 0.82f;
    const TextMetrics metrics = measureText(theme_.font, visibleLabel(labelText), fontSize);
    const float paddingX = theme_.padding * 1.25f;
    const float paddingY = theme_.padding * 0.55f;
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, metrics.width + paddingX * 2.0f,
            metrics.height + paddingY * 2.0f);
    const bool clicked = smallButtonImpl(labelText,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            metrics, fontSize);
    advanceLayout(bounds);
    return clicked;
}

bool Context::checkbox(StringView labelText, bool& value)
{
    // A largura do item vem do rótulo visível: com "##id" não há texto, e o item
    // é só a caixa, como no ImGui.
    const TextMetrics metrics = measureText(theme_.font, visibleLabel(labelText), scaledFontSize());
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, scaledWidgetHeight(), scaledWidgetHeight());
    const float rowWidth = bounds.width + theme_.windowPadding * 0.5f + metrics.width;
    const bool clicked = checkboxImpl(labelText, value,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            metrics,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, rowWidth,
                    bounds.height));
    advanceLayout(Rect(bounds.x, bounds.y, rowWidth, bounds.height));
    if (clicked) item_.edited = true;
    return clicked;
}

bool Context::toggleSwitch(StringView labelText, bool& value)
{
    const TextMetrics metrics = measureText(theme_.font, visibleLabel(labelText), scaledFontSize());
    const float switchWidth = scaledWidgetHeight() * 1.8f;
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, switchWidth, scaledWidgetHeight());
    const float rowWidth = bounds.width + theme_.windowPadding * 0.5f + metrics.width;
    const bool clicked = toggleSwitchImpl(labelText, value,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            metrics,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, rowWidth,
                    bounds.height));
    advanceLayout(Rect(bounds.x, bounds.y, rowWidth, bounds.height));
    if (clicked) item_.edited = true;
    return clicked;
}

bool Context::radioButton(StringView labelText, bool selected)
{
    const TextMetrics metrics = measureText(theme_.font, visibleLabel(labelText), scaledFontSize());
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, scaledWidgetHeight(), scaledWidgetHeight());
    const float rowWidth = bounds.width + theme_.windowPadding * 0.5f + metrics.width;
    const bool clicked = radioButtonImpl(labelText, selected,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            metrics,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, rowWidth,
                    bounds.height));
    advanceLayout(Rect(bounds.x, bounds.y, rowWidth, bounds.height));
    if (clicked) item_.edited = true;
    return clicked;
}

bool Context::selectable(StringView labelText, bool selected, unsigned flags, float width)
{
    selectableOverlap_ = (flags & SelectableFlags::AllowOverlap) != 0u;
    bool clicked = false;
    if ((flags & SelectableFlags::SpanColumns) != 0u && tableActive_)
    {
        const Rect row(table_->bounds.x, layout_.cursor.y, table_->bounds.width, scaledWidgetHeight());
        clicked = selectable(labelText, selected,
                Rect(row.x - layout_.origin.x, row.y - layout_.origin.y, row.width, row.height));
        const ItemStatus status = item_;
        // The cell only holds the label: the row must not widen its column.
        const float text =
                measureText(theme_.font, visibleLabel(labelText), scaledFontSize()).width;
        advanceLayout(Rect(layout_.cursor.x, row.y, text + theme_.windowPadding, row.height));
        item_ = status;
    }
    else
        clicked = selectable(labelText, selected, width);
    selectableOverlap_ = false;
    return clicked;
}

bool Context::selectable(StringView labelText, bool selected, float width)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool clicked = selectable(labelText, selected,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height));
    advanceLayout(bounds);
    if (clicked) item_.edited = true;
    return clicked;
}

bool Context::collapsingHeader(StringView labelText, bool& expanded, float width)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool open = collapsingHeader(labelText, expanded,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height));
    advanceLayout(bounds);
    return open;
}

bool Context::collapsingHeader(StringView labelText, bool& expanded, bool& openState, float width)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool open = collapsingHeader(labelText, expanded, openState,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height));
    advanceLayout(bounds);
    return open;
}

bool Context::treeNode(StringView labelText, bool& expanded, const TreeStyle& style, float width)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    Rect row = bounds;
    if (style.spanFullWidth) spanTreeRow(row);
    const bool open = treeNode(labelText, expanded, style,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height));
    advanceLayout(bounds);
    // The row is wider than what the layout advanced by: itemRect() answers for the row.
    if (style.spanFullWidth) item_.bounds = row;
    return open;
}

bool Context::collapsingHeader(StringView labelText, bool& expanded, const TreeStyle& style,
        float width)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    Rect row = bounds;
    if (style.spanFullWidth) spanTreeRow(row);
    const bool open = collapsingHeader(labelText, expanded, style,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height));
    advanceLayout(bounds);
    // The row is wider than what the layout advanced by: itemRect() answers for the row.
    if (style.spanFullWidth) item_.bounds = row;
    return open;
}

bool Context::treeNode(StringView labelText, bool& expanded, float width)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool open = treeNode(labelText, expanded,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height));
    advanceLayout(bounds);
    return open;
}

bool Context::treeItem(StringView labelText, bool& expanded, const TreeItemStyle& style,
        float width)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool selected = treeItem(labelText, expanded, style,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height));
    advanceLayout(bounds);
    return selected;
}

bool Context::treeItem(WidgetId nodeId, StringView labelText, bool& expanded,
        const TreeItemStyle& style, TreeDrop* drop, float width)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool selected = treeItem(nodeId, labelText, expanded, style,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            drop);
    advanceLayout(bounds);
    return selected;
}

bool Context::tabBar(StringView labelText, int& currentItem, Span<const StringView> items,
        float width)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool changed = tabBar(labelText, currentItem, items,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height));
    advanceLayout(bounds);
    return changed;
}

bool Context::listBox(StringView labelText, int& currentItem, Span<const StringView> items,
        float width, int visibleItems)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const int resolvedRows = visibleItems > 0 ? visibleItems : 1;
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth,
            scaledWidgetHeight() * static_cast<float>(resolvedRows));
    const bool changed = listBox(labelText, currentItem, items,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height));
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::listBox(StringView labelText, Span<bool> selected, Span<const StringView> items,
        float width, int visibleItems)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const int resolvedRows = visibleItems > 0 ? visibleItems : 1;
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth,
            scaledWidgetHeight() * static_cast<float>(resolvedRows));
    const bool changed = listBox(labelText, selected, items,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height));
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::styleSelector(StringView label, float width)
{
    static const ThemePreset presets[] = {
            ThemePreset::Dark, ThemePreset::Light, ThemePreset::Blender, ThemePreset::VSCode};
    const StringView names[] = {"Dark", "Light", "Blender", "VS Code"};
    int current = -1;
    for (int i = 0; i < 4 && current < 0; ++i)
    {
        const Theme preset = makeTheme(presets[i]);
        if (preset.windowBackground == theme_.windowBackground &&
                preset.buttonBackground == theme_.buttonBackground &&
                preset.textColor == theme_.textColor)
            current = i;
    }
    const int before = current;
    comboBox(label, current, Span<const StringView>(names, 4u), width);
    if (current == before || current < 0) return false;

    Theme next = makeTheme(presets[current]);
    static float Theme::*const metrics[] = {&Theme::fontSize, &Theme::titleBarHeight,
            &Theme::windowPadding, &Theme::widgetHeight, &Theme::sliderHeight,
            &Theme::itemSpacing, &Theme::padding, &Theme::borderRadius, &Theme::buttonHeight,
            &Theme::sliderTrackWidth, &Theme::inputHeight, &Theme::scrollbarWidth,
            &Theme::scrollbarMinThumb, &Theme::textEditPadding, &Theme::gutterPadding,
            &Theme::lineSpacing, &Theme::tooltipPadX, &Theme::tooltipPadY,
            &Theme::menuBarHeight, &Theme::menuItemHeight, &Theme::menuItemPadX,
            &Theme::menuMinWidth, &Theme::menuShadowSize, &Theme::selectableTextAlign,
            &Theme::scrollbarRounding, &Theme::scrollbarPadding, &Theme::splitAnimationSeconds};
    for (float Theme::*metric : metrics) next.*metric = theme_.*metric;
    next.font = theme_.font;
    // Not setTheme(): that drops the style and font stacks of an enclosing block.
    theme_ = next;
    return true;
}

bool Context::fontSelector(StringView label, float width)
{
    if (!textProvider_) return false;
    char text[32][24];
    StringView names[32];
    uint32_t count = textProvider_->faceCount();
    if (count > 32u) count = 32u;
    if (count == 0u) return false;
    const FontId base = fontDepth_ > 0 ? fonts_[0].font : theme_.font;
    for (uint32_t i = 0u; i < count; ++i)
    {
        snprintf(text[i], sizeof(text[i]), "Font %u, %.0f px", static_cast<unsigned>(i + 1u),
                textProvider_->bakedSize(FontId(i + 1u)));
        names[i] = StringView(text[i]);
    }
    int current = base.value >= 1u && base.value <= count ? static_cast<int>(base.value) - 1 : -1;
    const int before = current;
    comboBox(label, current, Span<const StringView>(names, count), width);
    if (current == before || current < 0) return false;

    const FontId chosen(static_cast<uint32_t>(current) + 1u);
    const float baked = textProvider_->bakedSize(chosen);
    FontId& font = fontDepth_ > 0 ? fonts_[0].font : theme_.font;
    float& size = fontDepth_ > 0 ? fonts_[0].size : theme_.fontSize;
    font = chosen;
    if (baked > 0.0f) size = baked;
    return true;
}

bool Context::comboBox(StringView labelText, int& currentItem, Span<const StringView> items,
        float width, unsigned flags)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool changed = comboBox(labelText, currentItem, items,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            flags);
    Rect header = bounds;
    if (flags != ComboFlags::None && !items.empty())
    {
        const bool valid = currentItem >= 0 &&
                static_cast<Span<const StringView>::size_type>(currentItem) < items.size();
        header.width = comboHeaderWidth(
                valid ? items[static_cast<Span<const StringView>::size_type>(currentItem)]
                      : StringView(),
                bounds.width, bounds.height, flags);
    }
    advanceLayout(header);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::sliderFloat(StringView labelText, float& value, float minimum, float maximum,
        float width, unsigned flags, const char* format)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool changed = sliderFloat(labelText, value, minimum, maximum,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            flags, format);
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::sliderInt(StringView labelText, int& value, int minimum, int maximum, float width,
        unsigned flags, const char* format)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool changed = sliderInt(labelText, value, minimum, maximum,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            flags, format);
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::sliderAngle(StringView labelText, float& radians, float degreesMinimum,
        float degreesMaximum, float width, unsigned flags, const char* format)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool changed = sliderAngle(labelText, radians, degreesMinimum, degreesMaximum,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            flags, format);
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::dragFloat(StringView labelText, float& value, float minimum, float maximum,
        float speed, float width, unsigned flags, const char* format)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool changed = dragFloat(labelText, value, minimum, maximum, speed,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            flags, format);
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::dragInt(StringView labelText, int& value, int minimum, int maximum, int speed,
        float width, unsigned flags, const char* format)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool changed = dragInt(labelText, value, minimum, maximum, speed,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            flags, format);
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::sliderFloat2(StringView labelText, float& x, float& y, float minimum, float maximum,
        float width, unsigned flags, const char* format)
{
    const float cell =
            componentWidth(width > 0.0f ? width : calcItemWidth(), theme_.itemSpacing, 2);
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = sliderFloat("x", x, minimum, maximum, cell, flags, format);
    sameLine();
    changed = sliderFloat("y", y, minimum, maximum, cell, flags, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::sliderFloat3(StringView labelText, float& x, float& y, float& z, float minimum,
        float maximum, float width, unsigned flags, const char* format)
{
    const float cell =
            componentWidth(width > 0.0f ? width : calcItemWidth(), theme_.itemSpacing, 3);
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = sliderFloat("x", x, minimum, maximum, cell, flags, format);
    sameLine();
    changed = sliderFloat("y", y, minimum, maximum, cell, flags, format) || changed;
    sameLine();
    changed = sliderFloat("z", z, minimum, maximum, cell, flags, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::sliderFloat4(StringView labelText, float& x, float& y, float& z, float& w,
        float minimum, float maximum, float width, unsigned flags, const char* format)
{
    const float cell =
            componentWidth(width > 0.0f ? width : calcItemWidth(), theme_.itemSpacing, 4);
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = sliderFloat("x", x, minimum, maximum, cell, flags, format);
    sameLine();
    changed = sliderFloat("y", y, minimum, maximum, cell, flags, format) || changed;
    sameLine();
    changed = sliderFloat("z", z, minimum, maximum, cell, flags, format) || changed;
    sameLine();
    changed = sliderFloat("w", w, minimum, maximum, cell, flags, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::sliderInt2(StringView labelText, int& x, int& y, int minimum, int maximum,
        float width, unsigned flags, const char* format)
{
    const float cell =
            componentWidth(width > 0.0f ? width : calcItemWidth(), theme_.itemSpacing, 2);
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = sliderInt("x", x, minimum, maximum, cell, flags, format);
    sameLine();
    changed = sliderInt("y", y, minimum, maximum, cell, flags, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::sliderInt3(StringView labelText, int& x, int& y, int& z, int minimum, int maximum,
        float width, unsigned flags, const char* format)
{
    const float cell =
            componentWidth(width > 0.0f ? width : calcItemWidth(), theme_.itemSpacing, 3);
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = sliderInt("x", x, minimum, maximum, cell, flags, format);
    sameLine();
    changed = sliderInt("y", y, minimum, maximum, cell, flags, format) || changed;
    sameLine();
    changed = sliderInt("z", z, minimum, maximum, cell, flags, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::sliderInt4(StringView labelText, int& x, int& y, int& z, int& w, int minimum,
        int maximum, float width, unsigned flags, const char* format)
{
    const float cell =
            componentWidth(width > 0.0f ? width : calcItemWidth(), theme_.itemSpacing, 4);
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = sliderInt("x", x, minimum, maximum, cell, flags, format);
    sameLine();
    changed = sliderInt("y", y, minimum, maximum, cell, flags, format) || changed;
    sameLine();
    changed = sliderInt("z", z, minimum, maximum, cell, flags, format) || changed;
    sameLine();
    changed = sliderInt("w", w, minimum, maximum, cell, flags, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::dragInt2(StringView labelText, int& x, int& y, int minimum, int maximum, int speed,
        float width, unsigned flags, const char* format)
{
    const float cell =
            componentWidth(width > 0.0f ? width : calcItemWidth(), theme_.itemSpacing, 2);
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = dragInt("x", x, minimum, maximum, speed, cell, flags, format);
    sameLine();
    changed = dragInt("y", y, minimum, maximum, speed, cell, flags, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::dragInt3(StringView labelText, int& x, int& y, int& z, int minimum, int maximum,
        int speed, float width, unsigned flags, const char* format)
{
    const float cell =
            componentWidth(width > 0.0f ? width : calcItemWidth(), theme_.itemSpacing, 3);
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = dragInt("x", x, minimum, maximum, speed, cell, flags, format);
    sameLine();
    changed = dragInt("y", y, minimum, maximum, speed, cell, flags, format) || changed;
    sameLine();
    changed = dragInt("z", z, minimum, maximum, speed, cell, flags, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::dragInt4(StringView labelText, int& x, int& y, int& z, int& w, int minimum,
        int maximum, int speed, float width, unsigned flags, const char* format)
{
    const float cell =
            componentWidth(width > 0.0f ? width : calcItemWidth(), theme_.itemSpacing, 4);
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = dragInt("x", x, minimum, maximum, speed, cell, flags, format);
    sameLine();
    changed = dragInt("y", y, minimum, maximum, speed, cell, flags, format) || changed;
    sameLine();
    changed = dragInt("z", z, minimum, maximum, speed, cell, flags, format) || changed;
    sameLine();
    changed = dragInt("w", w, minimum, maximum, speed, cell, flags, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

// O DragFloatRange2/DragIntRange2 do ImGui: o mínimo e o máximo numa só widget,
// duas caixas lado a lado a dividir a largura (é a mesma ideia dos drags de N
// componentes), com o rótulo no fim. Os limites de um são o que o outro tem, e o
// que se arrasta nunca passa para o lado do outro - é o que faz isto ser uma
// gama e não dois drags soltos.
bool Context::dragFloatRange2(StringView labelText, float& minimumValue, float& maximumValue,
        float minimumRange, float maximumRange, float speed, float width, const char* format,
        const char* formatMaximum, unsigned flags)
{
    const float total = width > 0.0f ? width : calcItemWidth();
    // O rótulo leva a largura dele (e é desenhado no fim, como no ImGui): o que
    // sobra é das duas caixas.
    const TextMetrics labelMetrics =
            measureText(theme_.font, visibleLabel(labelText), scaledFontSize());
    const float boxes = total - labelMetrics.width - theme_.windowPadding;
    const float cell = componentWidth(boxes > 0.0f ? boxes : total, theme_.itemSpacing, 2);
    if (cell <= 0.0f) return false;
    // Um intervalo dado ao contrário (minRange >= maxRange) é o sinal de que não há
    // limites de gama: as caixas deixam de ser limitadas por eles, mas continuam a
    // ser limitadas uma pela outra (é o que o ImGui faz com o FLT_MAX nos dois
    // sentidos).
    const bool bounded = minimumRange < maximumRange;
    const float lowLimit = bounded ? minimumRange : -FLT_MAX;
    const float lowCeiling =
            bounded ? (maximumValue < maximumRange ? maximumValue : maximumRange) : maximumValue;
    const float highFloor =
            bounded ? (minimumValue > minimumRange ? minimumValue : minimumRange) : minimumValue;
    const float highLimit = bounded ? maximumRange : FLT_MAX;
    pushId(labelText);
    bool changed = dragFloat("min", minimumValue, lowLimit, lowCeiling, speed, cell, flags, format);
    sameLine();
    changed = dragFloat("max", maximumValue, highFloor, highLimit, speed, cell, flags,
                      formatMaximum ? formatMaximum : format) ||
              changed;
    popId();
    // O rótulo fecha a linha (é o TextEx do ImGui).
    sameLine();
    alignTextToFramePadding();
    label(labelText);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::dragIntRange2(StringView labelText, int& minimumValue, int& maximumValue,
        int minimumRange, int maximumRange, int speed, float width, const char* format,
        const char* formatMaximum, unsigned flags)
{
    const float total = width > 0.0f ? width : calcItemWidth();
    const TextMetrics labelMetrics =
            measureText(theme_.font, visibleLabel(labelText), scaledFontSize());
    const float boxes = total - labelMetrics.width - theme_.windowPadding;
    const float cell = componentWidth(boxes > 0.0f ? boxes : total, theme_.itemSpacing, 2);
    if (cell <= 0.0f) return false;
    const bool bounded = minimumRange < maximumRange;
    const int lowLimit = bounded ? minimumRange : INT_MIN;
    const int lowCeiling =
            bounded ? (maximumValue < maximumRange ? maximumValue : maximumRange) : maximumValue;
    const int highFloor =
            bounded ? (minimumValue > minimumRange ? minimumValue : minimumRange) : minimumValue;
    const int highLimit = bounded ? maximumRange : INT_MAX;
    pushId(labelText);
    bool changed = dragInt("min", minimumValue, lowLimit, lowCeiling, speed, cell, flags, format);
    sameLine();
    changed = dragInt("max", maximumValue, highFloor, highLimit, speed, cell, flags,
                      formatMaximum ? formatMaximum : format) ||
              changed;
    popId();
    sameLine();
    alignTextToFramePadding();
    label(labelText);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::inputInt2(StringView labelText, int& x, int& y, float width, const char* format)
{
    const float cell =
            componentWidth(width > 0.0f ? width : calcItemWidth(), theme_.itemSpacing, 2);
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = inputInt("x", x, cell, format);
    sameLine();
    changed = inputInt("y", y, cell, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::inputInt3(StringView labelText, int& x, int& y, int& z, float width,
        const char* format)
{
    const float cell =
            componentWidth(width > 0.0f ? width : calcItemWidth(), theme_.itemSpacing, 3);
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = inputInt("x", x, cell, format);
    sameLine();
    changed = inputInt("y", y, cell, format) || changed;
    sameLine();
    changed = inputInt("z", z, cell, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::inputInt4(StringView labelText, int& x, int& y, int& z, int& w, float width,
        const char* format)
{
    const float cell =
            componentWidth(width > 0.0f ? width : calcItemWidth(), theme_.itemSpacing, 4);
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = inputInt("x", x, cell, format);
    sameLine();
    changed = inputInt("y", y, cell, format) || changed;
    sameLine();
    changed = inputInt("z", z, cell, format) || changed;
    sameLine();
    changed = inputInt("w", w, cell, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::inputDouble(StringView labelText, double& value, float width, int precision,
        const char* format, unsigned flags)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool changed = inputDouble(labelText, value,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            precision, format, flags);
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::inputDouble(StringView labelText, double& value, const Rect& bounds, int precision,
        const char* format, unsigned flags)
{
    char spec[16];
    if (!format)
    {
        snprintf(spec, sizeof(spec), "%%.%dg", precision);
        format = spec;
    }
    // O parse é o do campo de texto dos números; a diferença é não passar por um
    // float no meio, que é o que estraga um número com mais dígitos do que o float
    // tem.
    return numericField(labelText, value, realKind(false), bounds, format, flags);
}

bool Context::inputFloat2(StringView labelText, float& x, float& y, float width, int precision,
        const char* format)
{
    const float total = width > 0.0f ? width : calcItemWidth();
    const float cell = (total - theme_.itemSpacing) * 0.5f;
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = inputFloat("x", x, cell, precision, format);
    sameLine();
    changed = inputFloat("y", y, cell, precision, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::inputFloat3(StringView labelText, float& x, float& y, float& z, float width,
        int precision, const char* format)
{
    const float total = width > 0.0f ? width : calcItemWidth();
    const float cell = (total - theme_.itemSpacing * 2.0f) / 3.0f;
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = inputFloat("x", x, cell, precision, format);
    sameLine();
    changed = inputFloat("y", y, cell, precision, format) || changed;
    sameLine();
    changed = inputFloat("z", z, cell, precision, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::inputFloat4(StringView labelText, float& x, float& y, float& z, float& w, float width,
        int precision, const char* format)
{
    const float total = width > 0.0f ? width : calcItemWidth();
    const float cell = (total - theme_.itemSpacing * 3.0f) * 0.25f;
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = inputFloat("x", x, cell, precision, format);
    sameLine();
    changed = inputFloat("y", y, cell, precision, format) || changed;
    sameLine();
    changed = inputFloat("z", z, cell, precision, format) || changed;
    sameLine();
    changed = inputFloat("w", w, cell, precision, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::dragFloat2(StringView labelText, float& x, float& y, float minimum, float maximum,
        float speed, float width, unsigned flags, const char* format)
{
    const float total = width > 0.0f ? width : calcItemWidth();
    const float cell = (total - theme_.itemSpacing) * 0.5f;
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = dragFloat("x", x, minimum, maximum, speed, cell, flags, format);
    sameLine();
    changed = dragFloat("y", y, minimum, maximum, speed, cell, flags, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::dragFloat3(StringView labelText, float& x, float& y, float& z, float minimum,
        float maximum, float speed, float width, unsigned flags, const char* format)
{
    const float total = width > 0.0f ? width : calcItemWidth();
    const float cell = (total - theme_.itemSpacing * 2.0f) / 3.0f;
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = dragFloat("x", x, minimum, maximum, speed, cell, flags, format);
    sameLine();
    changed = dragFloat("y", y, minimum, maximum, speed, cell, flags, format) || changed;
    sameLine();
    changed = dragFloat("z", z, minimum, maximum, speed, cell, flags, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::dragFloat4(StringView labelText, float& x, float& y, float& z, float& w,
        float minimum, float maximum, float speed, float width, unsigned flags, const char* format)
{
    const float total = width > 0.0f ? width : calcItemWidth();
    const float cell = (total - theme_.itemSpacing * 3.0f) * 0.25f;
    if (cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = dragFloat("x", x, minimum, maximum, speed, cell, flags, format);
    sameLine();
    changed = dragFloat("y", y, minimum, maximum, speed, cell, flags, format) || changed;
    sameLine();
    changed = dragFloat("z", z, minimum, maximum, speed, cell, flags, format) || changed;
    sameLine();
    changed = dragFloat("w", w, minimum, maximum, speed, cell, flags, format) || changed;
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::stepperInt(StringView labelText, int& value, int minimum, int maximum, float width)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool changed = stepperInt(labelText, value, minimum, maximum,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height));
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

// ── O *Scalar (os tipos que não são float nem int) ───────────────────────────
bool Context::sliderScalar(StringView labelText, ScalarType type, void* data, const void* minimum,
        const void* maximum, const char* format, float width, unsigned flags)
{
    if (!data || !minimum || !maximum) return false;
    const double low = scalarToDouble(type, minimum);
    const double high = scalarToDouble(type, maximum);
    double working = scalarToDouble(type, data);
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool changed = sliderCore(labelText, working, low, high, scalarKind(type),
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            flags, format ? format : scalarDefaultFormat(type));
    if (working != scalarToDouble(type, data)) scalarFromDouble(type, data, working);
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::dragScalar(StringView labelText, ScalarType type, void* data, float speed,
        const void* minimum, const void* maximum, const char* format, float width, unsigned flags)
{
    if (!data) return false;
    const double low = minimum ? scalarToDouble(type, minimum) : -DBL_MAX;
    const double high = maximum ? scalarToDouble(type, maximum) : DBL_MAX;
    double working = scalarToDouble(type, data);
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool changed =
            dragCore(labelText, working, low, high, static_cast<double>(speed), scalarKind(type),
                    Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                            bounds.height),
                    flags, format ? format : scalarDefaultFormat(type));
    if (working != scalarToDouble(type, data)) scalarFromDouble(type, data, working);
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::inputScalar(StringView labelText, ScalarType type, void* data, const char* format,
        float width, unsigned flags, const void* step, const void* fastStep)
{
    if (!data) return false;
    double working = scalarToDouble(type, data);
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const float gap = theme_.itemSpacing * 0.5f;
    const float buttons = step ? (bounds.height + gap) * 2.0f : 0.0f;
    const Rect field(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y,
            bounds.width > buttons + bounds.height ? bounds.width - buttons : bounds.height,
            bounds.height);
    bool changed = numericField(labelText, working, scalarKind(type), field,
            format ? format : scalarDefaultFormat(type), flags);
    if (step && (flags & InputTextFlags::ReadOnly) == 0u)
    {
        const ItemStatus primary = item_;
        const Rect whole(item_.bounds.x, item_.bounds.y, field.width + buttons, field.height);
        const bool fast = fastStep && keyDown_[static_cast<uint32_t>(KeyCode::Control)];
        const double amount = scalarToDouble(type, fast ? fastStep : step);
        pushId(labelText);
        pushButtonRepeat(true);
        const Rect minus(field.x + field.width + gap, field.y, field.height, field.height);
        const Rect plus(minus.x + minus.width + gap, field.y, field.height, field.height);
        const double before = working;
        if (button("-", minus)) working -= amount;
        if (button("+", plus)) working += amount;
        popButtonRepeat();
        popId();
        keepItemStatus(primary, whole);
        changed = changed || working != before;
    }
    if (working != scalarToDouble(type, data)) scalarFromDouble(type, data, working);
    advanceLayout(Rect(bounds.x, bounds.y, field.width + buttons, bounds.height));
    if (changed) item_.edited = true;
    return changed;
}

namespace
{

size_t scalarSize(Context::ScalarType type)
{
    switch (type)
    {
        case Context::ScalarType::S8:
        case Context::ScalarType::U8:
            return 1u;
        case Context::ScalarType::S16:
        case Context::ScalarType::U16:
            return 2u;
        case Context::ScalarType::S32:
        case Context::ScalarType::U32:
        case Context::ScalarType::Float:
            return 4u;
        case Context::ScalarType::S64:
        case Context::ScalarType::U64:
        case Context::ScalarType::Double:
            return 8u;
    }
    return 0u;
}

} // namespace

bool Context::sliderScalarN(StringView labelText, ScalarType type, void* data, int count,
        const void* minimum, const void* maximum, const char* format, float width, unsigned flags)
{
    const float cell =
            componentWidth(width > 0.0f ? width : calcItemWidth(), theme_.itemSpacing, count);
    if (!data || count <= 0 || cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = false;
    for (int i = 0; i < count; ++i)
    {
        if (i > 0) sameLine();
        pushId(static_cast<uint64_t>(i));
        changed = sliderScalar("##v", type, static_cast<char*>(data) + scalarSize(type) * i,
                          minimum, maximum, format, cell, flags) ||
                  changed;
        popId();
    }
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::dragScalarN(StringView labelText, ScalarType type, void* data, int count, float speed,
        const void* minimum, const void* maximum, const char* format, float width, unsigned flags)
{
    const float cell =
            componentWidth(width > 0.0f ? width : calcItemWidth(), theme_.itemSpacing, count);
    if (!data || count <= 0 || cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = false;
    for (int i = 0; i < count; ++i)
    {
        if (i > 0) sameLine();
        pushId(static_cast<uint64_t>(i));
        changed = dragScalar("##v", type, static_cast<char*>(data) + scalarSize(type) * i, speed,
                          minimum, maximum, format, cell, flags) ||
                  changed;
        popId();
    }
    popId();
    if (changed) item_.edited = true;
    return changed;
}

bool Context::inputScalarN(StringView labelText, ScalarType type, void* data, int count,
        const char* format, float width, unsigned flags)
{
    const float cell =
            componentWidth(width > 0.0f ? width : calcItemWidth(), theme_.itemSpacing, count);
    if (!data || count <= 0 || cell <= 0.0f) return false;
    pushId(labelText);
    bool changed = false;
    for (int i = 0; i < count; ++i)
    {
        if (i > 0) sameLine();
        pushId(static_cast<uint64_t>(i));
        changed = inputScalar("##v", type, static_cast<char*>(data) + scalarSize(type) * i, format,
                          cell, flags) ||
                  changed;
        popId();
    }
    popId();
    if (changed) item_.edited = true;
    return changed;
}

void Context::setColorEditOptions(unsigned flags)
{
    colorEditOptions_ = flags & (ColorEditFlags::Float | ColorEditFlags::Uint8 |
                                        ColorEditFlags::DisplayRgb | ColorEditFlags::DisplayHsv |
                                        ColorEditFlags::DisplayHex | ColorEditFlags::PickerHueBar |
                                        ColorEditFlags::PickerHueWheel |
                                        ColorEditFlags::AlphaPreview |
                                        ColorEditFlags::AlphaPreviewHalf |
                                        ColorEditFlags::OptionsMenu | ColorEditFlags::NoAlphaBar);
}

unsigned Context::resolveColorEditFlags(unsigned flags) const
{
    const unsigned groups[6] = {
        ColorEditFlags::DisplayRgb | ColorEditFlags::DisplayHsv | ColorEditFlags::DisplayHex,
        ColorEditFlags::Float | ColorEditFlags::Uint8 | ColorEditFlags::Hdr,
        ColorEditFlags::PickerHueBar | ColorEditFlags::PickerHueWheel,
        ColorEditFlags::AlphaPreview | ColorEditFlags::AlphaPreviewHalf,
        ColorEditFlags::OptionsMenu, ColorEditFlags::NoAlphaBar
    };
    unsigned resolved = flags;
    for (unsigned group: groups)
        if ((flags & group) == 0u) resolved |= colorEditOptions_ & group;
    return resolved;
}

bool Context::colorHsvFields(float* channels, int count, bool real, bool hdr, bool bytes,
        WidgetId stateId, float cell)
{
    static const char* const IntegerFormats[4] = { "H:%d", "S:%d", "V:%d", "A:%d" };
    static const char* const RealFormats[4] = { "H:%.3f", "S:%.3f", "V:%.3f", "A:%.3f" };
    ColorPickerState* state = colorPickers_.find(stateId);
    if (!state)
    {
        colorPickers_.put(stateId, ColorPickerState());
        state = colorPickers_.find(stateId);
    }
    if (!state) return false;

    const float current[3] = { cleanChannel(channels[0]), cleanChannel(channels[1]),
        cleanChannel(channels[2]) };
    const float tolerance = bytes ? 0.51f / 255.0f : 1.0e-6f;
    bool external = !state->initialized;
    for (int i = 0; i < 3; ++i)
        external = external || fabsf(current[i] - state->last[i]) > tolerance;
    if (external)
    {
        float hue, saturation, value;
        rgbToHsvF(current, hue, saturation, value);
        // A grey has no hue and black no saturation: keep the ones chosen before.
        if (!state->initialized || saturation > 0.0f) state->hue = hue;
        if (!state->initialized || value > 0.0f) state->saturation = saturation;
        state->brightness = value;
        state->initialized = true;
        for (int i = 0; i < 3; ++i) state->last[i] = current[i];
    }

    float hsv[3] = { state->hue, state->saturation, state->brightness };
    bool edited = false;
    bool changed = false;
    for (int i = 0; i < count && cell > 0.0f; ++i)
    {
        pushId(static_cast<uint64_t>(i));
        const char* name = i < 3 ? "##hsv" : "##c";
        float& component = i < 3 ? hsv[i] : channels[3];
        bool moved = false;
        if (real)
            moved = dragFloat(name, component, 0.0f, hdr && i == 2 ? 65504.0f : 1.0f, 0.005f, cell,
                    SliderFlags::None, RealFormats[i]);
        else
        {
            int byte = static_cast<int>(clamp(component, 0.0f, 1.0f) * 255.0f + 0.5f);
            moved = dragInt(name, byte, 0, 255, 1, cell, SliderFlags::None, IntegerFormats[i]);
            if (moved) component = static_cast<float>(byte) / 255.0f;
        }
        if (i < 3) edited = edited || moved;
        else
            changed = changed || moved;
        popId();
        sameLine();
    }
    if (!edited) return changed;

    state->hue = hsv[0];
    state->saturation = clamp(hsv[1], 0.0f, 1.0f);
    state->brightness = cleanChannel(hsv[2]);
    float next[3];
    hsvToRgbF(state->hue, state->saturation, state->brightness, next);
    if (bytes)
        for (float& channel: next)
            channel = static_cast<float>(static_cast<int>(clamp(channel, 0.0f, 1.0f) * 255.0f +
                                                          0.5f)) /
                      255.0f;
    for (int i = 0; i < 3; ++i)
    {
        state->last[i] = next[i];
        if (next[i] == current[i]) continue;
        channels[i] = next[i];
        changed = true;
    }
    return changed;
}

bool Context::colorHexField(float* channels, int count, float strength, float width)
{
    const auto toByte = [](float channel) -> uint32_t
    { return static_cast<uint32_t>(clamp(channel, 0.0f, 1.0f) * 255.0f + 0.5f); };
    const auto pack = [&]() -> uint32_t
    {
        return toByte(channels[0] / strength) << 24 | toByte(channels[1] / strength) << 16 |
               toByte(channels[2] / strength) << 8 | (count > 3 ? toByte(channels[3]) : 255u);
    };
    const uint32_t packed = pack();
    const WidgetId id = makeWidgetId("##hex");
    const bool typing = hasKeyboardFocus(id) && colorHexId_ == id && colorHexColor_ == packed;
    if (typing) colorHexScratch_ = colorHexText_;
    else
    {
        char text[12];
        if (count > 3) snprintf(text, sizeof(text), "#%08X", static_cast<unsigned>(packed));
        else
            snprintf(text, sizeof(text), "#%06X", static_cast<unsigned>(packed >> 8));
        colorHexScratch_ = text;
    }
    setNextInputTextFilter(
            [](uint32_t c, void*) -> bool
            {
                return c == '#' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                       (c >= 'A' && c <= 'F');
            });
    const bool edited = inputText("##hex", colorHexScratch_,
            Rect(layout_.cursor.x - layout_.origin.x, layout_.cursor.y - layout_.origin.y, width,
                    scaledWidgetHeight()),
            InputTextFlags::CharsUppercase | InputTextFlags::AutoSelectAll);
    advanceLayout(Rect(layout_.cursor.x, layout_.cursor.y, width, scaledWidgetHeight()));

    bool changed = false;
    if (edited)
    {
        const char* text = colorHexScratch_.c_str();
        if (*text == '#') ++text;
        uint32_t bytes[4] = { 0u, 0u, 0u, 0u };
        int digits = 0;
        for (; text[digits] != '\0' && digits < 9; ++digits)
        {
            const char c = text[digits];
            const int digit = c >= '0' && c <= '9'   ? c - '0'
                              : c >= 'A' && c <= 'F' ? c - 'A' + 10
                              : c >= 'a' && c <= 'f' ? c - 'a' + 10
                                                     : -1;
            if (digit < 0 || digits >= 8) break;
            bytes[digits / 2] = bytes[digits / 2] * 16u + static_cast<uint32_t>(digit);
        }
        // Anything short of a whole colour is still being typed.
        if (text[digits] == '\0' && (digits == 6 || (digits == 8 && count > 3)))
        {
            for (int i = 0; i < (digits == 8 ? 4 : 3); ++i)
            {
                const uint32_t before = packed >> (24 - 8 * i) & 255u;
                if (bytes[i] == before) continue;
                channels[i] = static_cast<float>(bytes[i]) / 255.0f * (i < 3 ? strength : 1.0f);
                changed = true;
            }
        }
    }
    if (hasKeyboardFocus(id))
    {
        colorHexId_ = id;
        colorHexColor_ = pack();
        colorHexText_ = colorHexScratch_;
    }
    return changed;
}

bool Context::colorRgbFields(float* channels, int count, bool real, bool hdr, float cell)
{
    static const char* const IntegerFormats[4] = { "R:%d", "G:%d", "B:%d", "A:%d" };
    static const char* const RealFormats[4] = { "R:%.3f", "G:%.3f", "B:%.3f", "A:%.3f" };
    bool changed = false;
    for (int i = 0; i < count && cell > 0.0f; ++i)
    {
        pushId(static_cast<uint64_t>(i));
        if (real)
            changed = dragFloat("##c", channels[i], 0.0f, hdr && i < 3 ? 65504.0f : 1.0f, 0.005f,
                              cell, SliderFlags::None, RealFormats[i]) ||
                      changed;
        else
        {
            int byte = static_cast<int>(clamp(channels[i], 0.0f, 1.0f) * 255.0f + 0.5f);
            if (dragInt("##c", byte, 0, 255, 1, cell, SliderFlags::None, IntegerFormats[i]))
            {
                channels[i] = static_cast<float>(byte) / 255.0f;
                changed = true;
            }
        }
        popId();
        sameLine();
    }
    return changed;
}

void Context::colorOptionsMenu(WidgetId id, const Rect& target, unsigned callFlags,
        unsigned flags, const float* channels, int count, float strength, bool picker)
{
    const ItemStatus primary = item_;
    if (!contextMenu(combineIds(id, 0x4f5054ull), target, disabledDepth_ == 0u, true,
                PointerButton::Right))
    {
        item_ = primary;
        return;
    }
    const auto choice = [&](const char* name, unsigned group, unsigned bit, bool selected)
    {
        if (menuItem(name, StringView(), true, selected))
            colorEditOptions_ = (colorEditOptions_ & ~group) | bit;
    };
    const unsigned display = ColorEditFlags::DisplayRgb | ColorEditFlags::DisplayHsv |
                             ColorEditFlags::DisplayHex;
    const unsigned type = ColorEditFlags::Float | ColorEditFlags::Uint8 | ColorEditFlags::Hdr;
    const unsigned hue = ColorEditFlags::PickerHueBar | ColorEditFlags::PickerHueWheel;
    if (picker && (callFlags & hue) == 0u)
    {
        const bool wheel = (flags & ColorEditFlags::PickerHueWheel) != 0u;
        choice("Hue bar", hue, ColorEditFlags::PickerHueBar, !wheel);
        choice("Hue wheel", hue, ColorEditFlags::PickerHueWheel, wheel);
        menuSeparator();
    }
    if (!picker && (callFlags & display) == 0u)
    {
        const bool hex = (flags & ColorEditFlags::DisplayHex) != 0u;
        const bool hsv = !hex && (flags & ColorEditFlags::DisplayHsv) != 0u;
        choice("RGB", display, ColorEditFlags::DisplayRgb, !hex && !hsv);
        choice("HSV", display, ColorEditFlags::DisplayHsv, hsv);
        choice("Hex", display, ColorEditFlags::DisplayHex, hex);
        menuSeparator();
    }
    if (!picker && (callFlags & type) == 0u)
    {
        const bool real = (flags & ColorEditFlags::Float) != 0u;
        choice("0..255", type, ColorEditFlags::Uint8, !real);
        choice("0.0..1.0", type, ColorEditFlags::Float, real);
        menuSeparator();
    }
    float value[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    int byte[4] = { 0, 0, 0, 255 };
    for (int i = 0; i < count && i < 4; ++i)
    {
        value[i] = cleanChannel(channels[i]);
        byte[i] = static_cast<int>(
                clamp(i < 3 ? value[i] / strength : value[i], 0.0f, 1.0f) * 255.0f + 0.5f);
    }
    char text[96];
    if (menuItem("Copy as floats"))
    {
        if (count > 3)
            snprintf(text, sizeof(text), "(%.3ff, %.3ff, %.3ff, %.3ff)",
                    static_cast<double>(value[0]), static_cast<double>(value[1]),
                    static_cast<double>(value[2]), static_cast<double>(value[3]));
        else
            snprintf(text, sizeof(text), "(%.3ff, %.3ff, %.3ff)", static_cast<double>(value[0]),
                    static_cast<double>(value[1]), static_cast<double>(value[2]));
        backend_.setClipboardText(String(text));
    }
    if (menuItem("Copy as bytes"))
    {
        if (count > 3)
            snprintf(text, sizeof(text), "(%d,%d,%d,%d)", byte[0], byte[1], byte[2], byte[3]);
        else
            snprintf(text, sizeof(text), "(%d,%d,%d)", byte[0], byte[1], byte[2]);
        backend_.setClipboardText(String(text));
    }
    if (menuItem("Copy as hex"))
    {
        if (count > 3)
            snprintf(text, sizeof(text), "#%02X%02X%02X%02X", static_cast<unsigned>(byte[0]),
                    static_cast<unsigned>(byte[1]), static_cast<unsigned>(byte[2]),
                    static_cast<unsigned>(byte[3]));
        else
            snprintf(text, sizeof(text), "#%02X%02X%02X", static_cast<unsigned>(byte[0]),
                    static_cast<unsigned>(byte[1]), static_cast<unsigned>(byte[2]));
        backend_.setClipboardText(String(text));
    }
    endContextMenu();
    item_ = primary;
}

bool Context::colorEditN(StringView labelText, float* channels, int count, float width,
        unsigned flags, bool bytes, bool hsvStored)
{
    if (!channels || !currentWindow()) return false;
    if ((flags & ColorEditFlags::InputHsv) != 0u && !bytes)
    {
        const float stored[3] = { cleanChannel(channels[0]), cleanChannel(channels[1]),
            cleanChannel(channels[2]) };
        float rgba[4] = { 0.0f, 0.0f, 0.0f, count > 3 ? channels[3] : 1.0f };
        hsvToRgbF(stored[0], stored[1], stored[2], rgba);
        // The same state the HSV fields and the picker work on, so the hue survives a grey.
        const WidgetId stateId = combineIds(makeWidgetId(labelText), 0x485356ull);
        ColorPickerState state;
        state.hue = stored[0];
        state.saturation = stored[1];
        state.brightness = stored[2];
        state.initialized = true;
        for (int i = 0; i < 3; ++i) state.last[i] = rgba[i];
        colorPickers_.put(stateId, state);
        colorEditN(labelText, rgba, count, width, flags & ~unsigned(ColorEditFlags::InputHsv),
                false, true);
        const ColorPickerState* after = colorPickers_.find(stateId);
        if (!after) return false;
        bool sameColor = true;
        for (int i = 0; i < 3; ++i) sameColor = sameColor && fabsf(rgba[i] - after->last[i]) <= 1.0e-6f;
        float next[3] = { after->hue, after->saturation, after->brightness };
        if (!sameColor)
        {
            float hue, saturation, value;
            rgbToHsvF(rgba, hue, saturation, value);
            next[0] = saturation > 0.0f ? hue : stored[0];
            next[1] = value > 0.0f ? saturation : stored[1];
            next[2] = value;
        }
        bool changed = false;
        for (int i = 0; i < 3; ++i)
        {
            if (next[i] == stored[i]) continue;
            channels[i] = next[i];
            changed = true;
        }
        if (count > 3 && rgba[3] != channels[3] && rgba[3] == rgba[3])
        {
            channels[3] = rgba[3];
            changed = true;
        }
        item_.edited = changed;
        return changed;
    }
    const unsigned callFlags = flags;
    flags = resolveColorEditFlags(flags);
    const bool hdr = (flags & ColorEditFlags::Hdr) != 0u;
    const bool real = hdr || (flags & ColorEditFlags::Float) != 0u;
    const float total = width > 0.0f ? width : calcItemWidth();
    const float height = scaledWidgetHeight();
    const bool preview = (flags & ColorEditFlags::NoSmallPreview) == 0u;
    const float swatch = preview ? height : 0.0f;
    const float fields = preview ? total - swatch - theme_.itemSpacing : total;
    const float pickerSide = 170.0f;
    const auto toByte = [](float channel) -> int
    { return static_cast<int>(clamp(channel, 0.0f, 1.0f) * 255.0f + 0.5f); };
    // A bright colour is picked as its hue at full strength and scaled back.
    float strength = 1.0f;
    if (hdr)
        for (int i = 0; i < 3; ++i) strength = channels[i] > strength ? channels[i] : strength;

    bool changed = false;
    const Vec2 rowStart = layout_.cursor;
    const bool hex = (flags & ColorEditFlags::DisplayHex) != 0u;
    const bool hsv = !hex && (flags & ColorEditFlags::DisplayHsv) != 0u;
    // Keeps the hue and saturation the channels cannot hold.
    const WidgetId hsvId = combineIds(makeWidgetId(labelText), 0x485356ull);
    pushId(labelText);
    if ((flags & ColorEditFlags::NoInputs) == 0u && hex)
    {
        if (fields > 0.0f)
        {
            changed = colorHexField(channels, count, strength, fields);
            sameLine();
        }
    }
    else if ((flags & ColorEditFlags::NoInputs) == 0u && hsv)
        changed = colorHsvFields(channels, count, real, hdr, bytes, hsvId,
                componentWidth(fields, theme_.itemSpacing, count));
    else if ((flags & ColorEditFlags::NoInputs) == 0u)
        changed = colorRgbFields(channels, count, real, hdr,
                componentWidth(fields, theme_.itemSpacing, count));
    const Color shown(static_cast<uint8_t>(toByte(channels[0] / strength)),
            static_cast<uint8_t>(toByte(channels[1] / strength)),
            static_cast<uint8_t>(toByte(channels[2] / strength)),
            static_cast<uint8_t>(count > 3 ? toByte(channels[3]) : 255));
    char popup[40];
    snprintf(popup, sizeof(popup), "##color%llx",
            static_cast<unsigned long long>(makeWidgetId(labelText)));
    const TextMetrics metrics = measureText(theme_.font, visibleLabel(labelText), scaledFontSize());
    const Rect button(layout_.cursor.x, layout_.cursor.y, swatch, height);
    const bool labelled = (flags & ColorEditFlags::NoLabel) == 0u;
    bool clicked = false;
    if (preview)
        clicked = colorButtonImpl(labelText, shown,
                Rect(button.x - layout_.origin.x, button.y - layout_.origin.y, swatch, swatch),
                metrics, flags);
    else if (DrawList* drawList = labelled ? currentDrawList() : nullptr)
        drawText(*drawList, theme_.font, visibleLabel(labelText),
                Vec2(button.x + theme_.padding, button.y + (height - metrics.height) * 0.5f),
                scaledFontSize(), theme_.labelText, contentClip());
    advanceLayout(Rect(button.x, button.y,
            swatch + (labelled ? theme_.padding + metrics.width : 0.0f), height));
    if (preview && (flags & ColorEditFlags::DragDrop) != 0u)
    {
        Color dropped;
        if (dragColor(shown, Rect(button.x - layout_.origin.x, button.y - layout_.origin.y, swatch,
                                     swatch),
                    &dropped))
        {
            channels[0] = static_cast<float>(dropped.r) / 255.0f;
            channels[1] = static_cast<float>(dropped.g) / 255.0f;
            channels[2] = static_cast<float>(dropped.b) / 255.0f;
            if (count > 3) channels[3] = static_cast<float>(dropped.a) / 255.0f;
            changed = true;
        }
    }
    if ((flags & ColorEditFlags::OptionsMenu) != 0u)
        colorOptionsMenu(makeWidgetId("##row"),
                Rect(rowStart.x, rowStart.y, button.x + swatch - rowStart.x, height), callFlags,
                flags, channels, count, strength, false);
    const float bars = ((flags & ColorEditFlags::PickerHueWheel) != 0u ? 0.0f : 1.0f) +
                       (count > 3 && (flags & ColorEditFlags::NoAlphaBar) == 0u ? 1.0f : 0.0f);
    if (clicked && (flags & ColorEditFlags::NoPicker) == 0u)
        openPopupSized(popup, Vec2(item_.bounds.x, item_.bounds.y + swatch + theme_.itemSpacing),
                Vec2(pickerSide + (14.0f + theme_.windowPadding) * bars + 2.0f +
                                theme_.windowPadding * 2.0f,
                        0.0f));
    const ItemStatus primary = item_;
    if (beginPopup(popup))
    {
        Color picked = shown;
        pickerAlpha_ = count > 3;
        // In HSV the fields and the picker share the hue and saturation.
        const WidgetId pickerId = makeWidgetId("##picker");
        const bool shares = hsv || hsvStored;
        const ColorPickerState* known = shares ? colorPickers_.find(hsvId) : nullptr;
        if (known)
        {
            ColorPickerState shared = *known;
            shared.brightness = clamp(known->brightness / strength, 0.0f, 1.0f);
            shared.lastColor = shown;
            colorPickers_.put(pickerId, shared);
        }
        const bool edited = colorEdit("##picker", picked, availableWidth(), pickerSide,
                (callFlags & (ColorEditFlags::PickerHueBar | ColorEditFlags::PickerHueWheel)) |
                        (flags & (ColorEditFlags::OptionsMenu | ColorEditFlags::NoAlphaBar)));
        pickerAlpha_ = true;
        if (edited)
        {
            channels[0] = static_cast<float>(picked.r) / 255.0f * strength;
            channels[1] = static_cast<float>(picked.g) / 255.0f * strength;
            channels[2] = static_cast<float>(picked.b) / 255.0f * strength;
            if (count > 3) channels[3] = static_cast<float>(picked.a) / 255.0f;
            changed = true;
        }
        ColorPickerState* kept = shares ? colorPickers_.find(hsvId) : nullptr;
        if (const ColorPickerState* used = kept ? colorPickers_.find(pickerId) : nullptr)
        {
            kept->hue = used->hue;
            kept->saturation = used->saturation;
            if (edited)
            {
                kept->brightness = used->brightness * strength;
                for (int i = 0; i < 3; ++i) kept->last[i] = cleanChannel(channels[i]);
            }
        }
        endPopup();
    }
    item_ = primary;
    item_.edited = changed;
    popId();
    return changed;
}

bool Context::colorEdit3(StringView labelText, float* rgb, float width, unsigned flags)
{
    return colorEditN(labelText, rgb, 3, width, flags, false);
}

bool Context::colorEdit4(StringView labelText, float* rgba, float width, unsigned flags)
{
    return colorEditN(labelText, rgba, 4, width, flags, false);
}

bool Context::colorEdit4(StringView labelText, Color& value, float width, unsigned flags)
{
    float channels[4] = { static_cast<float>(value.r) / 255.0f, static_cast<float>(value.g) / 255.0f,
        static_cast<float>(value.b) / 255.0f, static_cast<float>(value.a) / 255.0f };
    if (!colorEditN(labelText, channels, 4, width,
                flags & ~unsigned(ColorEditFlags::Hdr),
                (flags & ColorEditFlags::InputHsv) == 0u))
        return false;
    value = Color(static_cast<uint8_t>(channels[0] * 255.0f + 0.5f),
            static_cast<uint8_t>(channels[1] * 255.0f + 0.5f),
            static_cast<uint8_t>(channels[2] * 255.0f + 0.5f),
            static_cast<uint8_t>(channels[3] * 255.0f + 0.5f));
    return true;
}

uint64_t Context::packDragColor(const Color& color)
{
    return static_cast<uint64_t>(color.r) << 24u | static_cast<uint64_t>(color.g) << 16u |
           static_cast<uint64_t>(color.b) << 8u | static_cast<uint64_t>(color.a);
}

Color Context::unpackDragColor(uint64_t data)
{
    return Color(static_cast<uint8_t>(data >> 24u), static_cast<uint8_t>(data >> 16u),
            static_cast<uint8_t>(data >> 8u), static_cast<uint8_t>(data));
}

bool Context::dragColor(const Color& color, const Rect& bounds, Color* target)
{
    const WidgetId source = item_.id;
    char text[12] = "";
    if (pointer_.pressed[buttonIndex(PointerButton::Left)])
        snprintf(text, sizeof(text), "#%02X%02X%02X%02X", static_cast<unsigned>(color.r),
                static_cast<unsigned>(color.g), static_cast<unsigned>(color.b),
                static_cast<unsigned>(color.a));
    if (!item_.disabled)
        beginDragSource(source, colorDragType(), packDragColor(color), text, bounds);
    DragDropPayload payload;
    if (!target || item_.disabled || !dragDrop_.active || dragDrop_.payload.source == source ||
            !acceptDragDropTarget(colorDragType(), bounds, payload))
        return false;
    *target = unpackDragColor(payload.data);
    return true;
}

bool Context::colorPalette(StringView id, Span<const Color> colors, Color& value, float swatch)
{
    return colorPaletteImpl(id, colors.data(), nullptr, colors.size(), value, swatch);
}

bool Context::colorPaletteEdit(StringView id, Span<Color> colors, Color& value, float swatch)
{
    return colorPaletteImpl(id, colors.data(), colors.data(), colors.size(), value, swatch);
}

bool Context::colorPaletteImpl(StringView idText, const Color* colors, Color* editable,
        size_t count, Color& value, float swatch)
{
    DrawList* drawList = currentDrawList();
    if (!currentWindow() || !drawList || !colors || count == 0u) return false;
    const float side = swatch > 0.0f && swatch < 4096.0f ? swatch : scaledWidgetHeight();
    const float gap = theme_.itemSpacing * 0.5f;
    const float fit = (availableWidth() + gap) / (side + gap);
    const size_t columns = fit > 1.0f && fit < 65536.0f ? static_cast<size_t>(fit) : 1u;
    const Vec2 start = layout_.cursor;
    bool changed = false;
    pushId(idText);
    const float step = side + gap;
    for (size_t i = 0u; i < count; ++i)
    {
        const Rect bounds(start.x - layout_.origin.x + static_cast<float>(i % columns) * step,
                start.y - layout_.origin.y + static_cast<float>(i / columns) * step, side, side);
        const Color color = colors[i];
        pushId(static_cast<uint64_t>(i));
        const bool clicked = colorButtonImpl("##swatch", color, bounds, TextMetrics(),
                ColorEditFlags::NoLabel | ColorEditFlags::AlphaPreview);
        Color dropped;
        if (dragColor(color, bounds, editable ? &dropped : nullptr) && !(dropped == color))
        {
            editable[i] = dropped;
            changed = true;
        }
        popId();
        if (editable && !item_.disabled && !(value == color) &&
                pointerPressedIn(intersect(contentRect(bounds), contentClip()),
                        buttonIndex(PointerButton::Right)))
        {
            editable[i] = value;
            changed = true;
        }
        if (clicked && !(value == color))
        {
            value = color;
            changed = true;
        }
        if (value == colors[i])
            drawList->addRect(contentRect(bounds), theme_.focusColor, contentClip(), 2.0f);
    }
    popId();
    const size_t across = count < columns ? count : columns;
    const size_t rows = (count + columns - 1u) / columns;
    const Rect whole(start.x, start.y, static_cast<float>(across) * (side + gap) - gap,
            static_cast<float>(rows) * (side + gap) - gap);
    advanceLayout(whole);
    setItemHoverRect(whole);
    item_.edited = changed;
    return changed;
}

DrawList& Context::windowDrawList()
{
    DrawList* list = currentDrawList();
    return list ? *list : foregroundDrawList_;
}

Rect Context::windowDrawClip() const
{
    return currentWindow() ? contentClip()
                           : Rect(0.0f, 0.0f, frame_.displaySize.x, frame_.displaySize.y);
}

void Context::countDrawn(WindowState& window) const
{
    uint32_t indices = 0u;
    window.drawnCommands = 0u;
    const DrawList* lists[2] = { &window.drawList, &window.overlayDrawList };
    for (int k = 0; k < 2; ++k)
    {
        const DrawData data = lists[k]->data(frame_.displaySize, frame_.dpiScale);
        window.drawnCommands += static_cast<uint32_t>(data.commands.size());
        for (Span<const DrawCommand>::size_type i = 0; i < data.commands.size(); ++i)
            if (data.commands[i].type == DrawCommandType::Geometry)
                indices += data.commands[i].payload.geometry.indexCount;
    }
    window.drawnTriangles = indices / 3u;
}

void Context::metricsWindow(bool* open)
{
    if (open && !*open) return;
    metricsFrame_ = frameNumber_;
    WindowOptions options;
    options.autoResize = true;
    const auto line = [this](const char* format, auto... values)
    {
        char text[160];
        snprintf(text, sizeof(text), format, values...);
        label(text);
    };
    const FrameStats stats = frameStats_;
    if (beginWindow("Metrics", Rect(40.0f, 40.0f, 0.0f, 0.0f), options, open))
    {
        const float rate = stats.framesPerSecond;
        line("%.2f ms/frame (%.1f FPS)", static_cast<double>(rate > 0.0f ? 1000.0f / rate : 0.0f),
                static_cast<double>(rate));
        line("%u vertices, %u indices (%u triangles)", stats.vertices, stats.indices,
                stats.indices / 3u);
        line("%u draw commands, %u windows", stats.commands, stats.windows);
        separator();
        line("pointer %.0f, %.0f   captured: %s", static_cast<double>(pointer_.position.x),
                static_cast<double>(pointer_.position.y), capturesPointer() ? "yes" : "no");
        line("hovered %llx", static_cast<unsigned long long>(hotWidget_));
        line("active  %llx", static_cast<unsigned long long>(activeWidget_));
        line("focused %llx", static_cast<unsigned long long>(focusedWidget_));
        separator();
        for (ct::Vector<WindowHandle>::size_type i = 0; i < windowOrder_.size(); ++i)
        {
            const WindowState* window = windows_.get(windowOrder_[i]);
            if (!window || !window->open || !windowSubmittedRecently(*window)) continue;
            line("%llx  %.0f, %.0f  %.0f x %.0f  %u triangles, %u commands",
                    static_cast<unsigned long long>(window->id),
                    static_cast<double>(window->bounds.x), static_cast<double>(window->bounds.y),
                    static_cast<double>(window->bounds.width),
                    static_cast<double>(window->bounds.height), window->drawnTriangles,
                    window->drawnCommands);
        }
    }
    endWindow();
}

namespace
{
const char* debugEventName(DebugEvent kind)
{
    switch (kind)
    {
        case DebugEvent::Pressed: return "pressed";
        case DebugEvent::Clicked: return "clicked";
        case DebugEvent::Activated: return "activated";
        case DebugEvent::Deactivated: return "deactivated";
        case DebugEvent::FocusChanged: return "focus";
        case DebugEvent::PopupOpened: return "popup opened";
        case DebugEvent::PopupClosed: return "popup closed";
        case DebugEvent::WindowRaised: return "window raised";
        case DebugEvent::IdClash: return "ID CLASH";
        case DebugEvent::Unclosed: return "NOT CLOSED";
        case DebugEvent::Unopened: return "NOT OPENED";
        case DebugEvent::None: break;
    }
    return "";
}

int debugEntryText(const DebugEntry& entry, char* out, size_t size)
{
    return snprintf(out, size, "%llu  %s  %llx  %s", static_cast<unsigned long long>(entry.frame),
            debugEventName(entry.kind), static_cast<unsigned long long>(entry.id), entry.label);
}
} // namespace

void Context::debugLogWindow(bool* open)
{
    if (open && !*open) return;
    WindowOptions options;
    options.minimumSize = Vec2(260.0f, 160.0f);
    if (beginWindow("Debug Log", Rect(80.0f, 80.0f, 420.0f, 320.0f), options, open))
    {
        bool record = debugLog();
        if (checkbox("Record", record)) setDebugLog(record);
        sameLine();
        checkbox("Only ID clashes", debugClashesOnly_);
        sameLine();
        if (smallButton("Clear")) clearDebugLog();
        sameLine();
        const bool copy = smallButton("Copy");

        int shown[DebugState::kCapacity];
        int count = 0;
        for (int i = 0; i < debugLogCount(); ++i)
            if (!debugClashesOnly_ || debugLogEntry(i).kind == DebugEvent::IdClash) shown[count++] = i;

        char text[128];
        if (copy)
        {
            String all;
            for (int i = 0; i < count; ++i)
            {
                debugEntryText(debugLogEntry(shown[i]), text, sizeof(text));
                all.append(text);
                all.append("\n");
            }
            backend_.setClipboardText(all);
        }

        const float rowHeight = scaledFontSize() + 6.0f;
        const Rect area = contentClip();
        const float height = area.y + area.height - layout_.cursor.y - theme_.padding;
        int first = 0, last = 0;
        if (beginVirtualList("entries", count, rowHeight, height, first, last))
        {
            if (scrollY() >= maximumScrollY() - 1.0f) setScrollY(static_cast<float>(count) * rowHeight);
            for (int i = first; i < last; ++i)
            {
                const DebugEntry entry = debugLogEntry(shown[i]);
                debugEntryText(entry, text, sizeof(text));
                const Rect row = virtualListItemRect(i);
                textItem(text, entry.kind == DebugEvent::IdClash ? theme_.msgBoxWarning : theme_.textColor,
                        Vec2(row.x + 4.0f, row.y + 3.0f));
            }
            endVirtualList();
        }
    }
    endWindow();
}

// The name of the level just pushed.
void Context::idToolName(StringView name)
{
    const size_t level = static_cast<size_t>(idStack_.size()) - 1u;
    if (level >= static_cast<size_t>(IdTool::kLevels)) return;
    idTool_->stack[level].id = idStack_.back();
    copyName(idTool_->stack[level].name, name);
}

void Context::idToolCapture(WidgetId id)
{
    IdTool& tool = *idTool_;
    tool.pathCount = 0;
    for (size_t i = 0u; i < idStack_.size() && i < static_cast<size_t>(IdTool::kLevels); ++i)
    {
        IdTool::Level& level = tool.path[tool.pathCount++];
        level = tool.stack[i];
        // Pushed by a path that gives no name.
        if (level.id != idStack_[i]) level = IdTool::Level();
        level.id = idStack_[i];
    }
    IdTool::Level& last = tool.path[tool.pathCount++];
    last = tool.item.id == id ? tool.item : IdTool::Level();
    last.id = id;
}

String Context::idStackPath() const
{
    String path;
    if (!idTool_) return path;
    for (int i = 0; i < idTool_->pathCount; ++i)
    {
        const IdTool::Level& level = idTool_->path[i];
        if (i > 0) path.append("/");
        char number[24];
        snprintf(number, sizeof(number), "%llx", static_cast<unsigned long long>(level.id));
        path.append(level.name[0] != '\0' ? level.name : number);
    }
    return path;
}

void Context::startItemPicker()
{
    if (!idTool_) idTool_ = new IdTool();
    idTool_->usedFrame = frameNumber_;
    idTool_->picking = true;
    idTool_->pinned = false;
    idTool_->target = InvalidWidgetId;
    idTool_->pathCount = 0;
}

bool Context::isPickingItem() const
{
    return idTool_ && idTool_->picking;
}

bool Context::itemPicked() const
{
    return idTool_ && idTool_->pickedFrame != 0u && idTool_->pickedFrame == frameNumber_;
}

// After the events: the click that picks must not reach the item.
void Context::updateItemPicker()
{
    IdTool& tool = *idTool_;
    tool.usedFrame = frameNumber_;
    tool.targetBounds = Rect();
    if (hotLastFrame_ != tool.target) tool.pathCount = 0;
    tool.target = hotLastFrame_;
    const uint32_t left = buttonIndex(PointerButton::Left);
    if (escapePressed_)
    {
        escapePressed_ = false;
        keyPressed_[static_cast<uint32_t>(KeyCode::Escape)] = false;
        tool.picking = false;
    }
    else if (pointer_.pressed[left])
    {
        pointer_.pressed[left] = pointer_.down[left] = pointer_.released[left] = false;
        doubleClicked_[left] = false;
        // A click on nothing goes on picking.
        if (tool.target == InvalidWidgetId) return;
        tool.picking = false;
        tool.pinned = true;
        tool.pickedFrame = frameNumber_;
    }
}

void Context::drawItemPicker()
{
    const Rect screen(0.0f, 0.0f, frame_.displaySize.x, frame_.displaySize.y);
    const Rect& at = idTool_->targetBounds;
    if (at.width > 0.0f && at.height > 0.0f)
    {
        frameDrawList_.addRectFilled(at, Color(255u, 200u, 40u, 50u), screen);
        frameDrawList_.addRect(at, Color(255u, 200u, 40u, 255u), screen, 2.0f);
    }
    setPointerCursor(PointerCursor::Hand);
}

void Context::idStackWindow(bool* open)
{
    if (open && !*open) return;
    if (!idTool_) idTool_ = new IdTool();
    idTool_->usedFrame = frameNumber_;
    WindowOptions options;
    options.minimumSize = Vec2(260.0f, 120.0f);
    const bool shown =
            beginWindow("ID Stack Tool", Rect(120.0f, 120.0f, 420.0f, 240.0f), options, open);
    if (!idTool_->picking && !idTool_->pinned && (!shown || !isWindowHovered()))
        if (hotLastFrame_ != InvalidWidgetId) idTool_->target = hotLastFrame_;
    if (shown)
    {
        const IdTool& tool = *idTool_;
        if (smallButton("Pick item")) startItemPicker();
        if (tool.pinned)
        {
            sameLine();
            if (smallButton("Follow pointer")) idTool_->pinned = false;
        }
        if (tool.pathCount == 0) textDisabled("Hover an item to see its ids.");
        else
        {
            const String path = idStackPath();
            sameLine();
            if (smallButton("Copy path")) backend_.setClipboardText(path);
            label(path);
            separator();
            for (int i = 0; i < tool.pathCount; ++i)
            {
                char line[80];
                snprintf(line, sizeof(line), "%016llx  %s",
                        static_cast<unsigned long long>(tool.path[i].id),
                        tool.path[i].name[0] != '\0' ? tool.path[i].name : "(no name)");
                label(line);
            }
        }
    }
    endWindow();
}

void Context::userGuide()
{
    bulletText("Drag the title bar to move a window, the lower right corner to resize it.");
    bulletText("Double-click the title bar to collapse a window that has the arrow.");
    bulletText("Click a drag box without moving to type the value. A slider has a field beside it.");
    bulletText("Tab and Shift+Tab go through the fields.");
    bulletText("While typing:");
    indent();
    bulletText("Ctrl+Left/Right jump a word.");
    bulletText("Double-click selects a word, Ctrl+A everything.");
    bulletText("Ctrl+X/C/V cut, copy and paste.");
    bulletText("Ctrl+Z undoes, Ctrl+Y or Ctrl+Shift+Z redoes.");
    unindent();
    bulletText("With keyboard navigation on:");
    indent();
    bulletText("The arrows move between items.");
    bulletText("Enter uses the item.");
    bulletText("Left and Right change a slider or a drag box.");
    bulletText("Escape leaves a field and closes a popup.");
    bulletText("Ctrl+Tab goes to the next window.");
    unindent();
}

bool Context::inputText(StringView labelText, String& value, float width, unsigned flags)
{
    return inputTextWithHint(labelText, StringView(), value, width, flags);
}

bool Context::inputTextWithHint(StringView labelText, StringView hint, String& value, float width,
        unsigned flags)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool changed = inputTextWithHint(labelText, hint, value,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            flags);
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::inputTextFilter(StringView labelText, TextFilter& filter, float width)
{
    return inputText(labelText, filter.text, width);
}

bool Context::inputTextMultiline(StringView labelText, String& value, float width, float height,
        bool followTail, unsigned flags)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const float resolvedHeight = height > scaledWidgetHeight() ? height : scaledWidgetHeight();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, resolvedHeight);
    const bool changed = inputTextMultiline(labelText, value,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            followTail, flags);
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::inputInt(StringView labelText, int& value, float width, const char* format,
        unsigned flags)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool changed = inputInt(labelText, value,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            format, flags);
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::inputFloat(StringView labelText, float& value, float width, int precision,
        const char* format, unsigned flags)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    const bool changed = inputFloat(labelText, value,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            precision, format, flags);
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

bool Context::colorButton(StringView labelText, const Color& value, float width, float height)
{
    const TextMetrics metrics = measureText(theme_.font, visibleLabel(labelText), scaledFontSize());
    const float resolvedWidth = width > 0.0f ? width : (theme_.padding * 2.0f + 32.0f);
    const float resolvedHeight = height > 0.0f ? height : scaledWidgetHeight();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, resolvedHeight);
    const bool clicked = colorButtonImpl(labelText, value,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            metrics);
    advanceLayout(
            Rect(bounds.x, bounds.y, bounds.width + theme_.padding + metrics.width, bounds.height));
    if (clicked) item_.edited = true;
    return clicked;
}

bool Context::colorEdit(StringView labelText, Color& value, float width, float height,
        unsigned flags, const Color* reference)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const float minimumHeight = scaledWidgetHeight() * 3.0f;
    float resolvedHeight = height > minimumHeight ? height : minimumHeight;
    // Rows of fields go below the height asked for the picker.
    if ((flags & ColorEditFlags::NoInputs) == 0u)
        for (unsigned row = ColorEditFlags::DisplayRgb; row <= ColorEditFlags::DisplayHex;
                row <<= 1)
            if ((flags & row) != 0u)
                resolvedHeight += scaledWidgetHeight() + theme_.itemSpacing;
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, resolvedHeight);
    const bool changed = colorEdit(labelText, value,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            flags, reference);
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

void Context::image(TextureId texture, float width, float height, const Vec2& uvMin,
        const Vec2& uvMax, const Color& tint)
{
    if (width <= 0.0f || height <= 0.0f) return;
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, width, height);
    image(texture,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            uvMin, uvMax, tint);
    advanceLayout(bounds);
}

void Context::image(TextureId texture, float width, float height, const Vec2& uvMin,
        const Vec2& uvMax, const Color& tint, const Color& background)
{
    if (width <= 0.0f || height <= 0.0f) return;
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, width, height);
    image(texture,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            uvMin, uvMax, tint, background);
    advanceLayout(bounds);
}

bool Context::imageButton(StringView labelText, TextureId texture, float width, float height,
        const Vec2& uvMin, const Vec2& uvMax, const Color& tint)
{
    if (width <= 0.0f || height <= 0.0f) return false;
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, width, height);
    const bool clicked = imageButton(labelText, texture,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            uvMin, uvMax, tint);
    advanceLayout(bounds);
    return clicked;
}

bool Context::imageButton(StringView labelText, TextureId texture, float width, float height,
        const Vec2& uvMin, const Vec2& uvMax, const Color& tint, const Color& background)
{
    if (width <= 0.0f || height <= 0.0f) return false;
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, width, height);
    const bool clicked = imageButton(labelText, texture,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            uvMin, uvMax, tint, background);
    advanceLayout(bounds);
    return clicked;
}

bool Context::smallImageButton(StringView labelText, TextureId texture, float size,
        const Vec2& uvMin, const Vec2& uvMax, const Color& tint)
{
    const float resolvedSize = size > 0.0f ? size : scaledFontSize() + theme_.padding * 1.4f;
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedSize, resolvedSize);
    const bool clicked = smallImageButton(labelText, texture,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            uvMin, uvMax, tint);
    advanceLayout(bounds);
    return clicked;
}

bool Context::beginChild(StringView idText, float height, bool border, float width)
{
    if (height <= 0.0f) return false;
    ChildOptions options;
    options.height = height;
    options.border = border;
    options.width = width;
    return beginChild(idText, options);
}

// The right edge, the bottom one and the corner of a child, inside its padding.
void Context::dragChildEdges(ChildScrollState& scroll, WidgetId id, const ChildOptions& options,
        Rect& outer, const Rect& clip)
{
    const uint32_t left = buttonIndex(PointerButton::Left);
    const WidgetId rightId = combineIds(id, 0x45444745ull);
    const WidgetId bottomId = combineIds(id, 0x45444746ull);
    const WidgetId cornerId = combineIds(id, 0x45444747ull);
    const float band = larger(theme_.padding, 4.0f);
    const Vec2 at = pointer_.position;
    const bool over = pointerOver(intersect(outer, clip));
    const bool overRight = over && options.resizeX && at.x >= outer.right() - band;
    const bool overBottom = over && options.resizeY && at.y >= outer.bottom() - band;
    if ((overRight || overBottom) && activeWidget_ == InvalidWidgetId &&
            pointerPressedIn(intersect(outer, clip), left))
    {
        activeWidget_ = overRight && overBottom ? cornerId : overRight ? rightId : bottomId;
        scroll.grab = Vec2(outer.right() - at.x, outer.bottom() - at.y);
    }
    const bool corner = activeWidget_ == cornerId;
    const bool dragX = corner || activeWidget_ == rightId;
    const bool dragY = corner || activeWidget_ == bottomId;
    if (dragX || dragY)
    {
        const float least = scaledWidgetHeight() + theme_.padding * 2.0f;
        const Vec2 most = options.maximumSize;
        if (dragX)
        {
            scroll.size.x = larger(at.x + scroll.grab.x - outer.x, larger(options.minimumSize.x, least));
            if (most.x > 0.0f && scroll.size.x > most.x) scroll.size.x = most.x;
            outer.width = scroll.size.x;
        }
        if (dragY)
        {
            scroll.size.y = larger(at.y + scroll.grab.y - outer.y, larger(options.minimumSize.y, least));
            if (most.y > 0.0f && scroll.size.y > most.y) scroll.size.y = most.y;
            outer.height = scroll.size.y;
        }
        if (!pointer_.down[left]) activeWidget_ = InvalidWidgetId;
    }
    const bool free = activeWidget_ == InvalidWidgetId;
    const bool showX = dragX || (free && overRight), showY = dragY || (free && overBottom);
    if (showX || showY)
        pointerCursor_ = showX && showY ? PointerCursor::Move
                         : showX        ? PointerCursor::ResizeHorizontal
                                        : PointerCursor::ResizeVertical;
}

WidgetId Context::childWidgetId(StringView idText) const
{
    WidgetId own = makeWidgetId(idText);
    // Children of the same name in two cells are two children.
    if (tableActive_ && table_->container == tableContainer() && table_->column >= 0)
        own = combineIds(own, (static_cast<uint64_t>(table_->row + 1) << 16u) |
                                      static_cast<uint64_t>(tableModelColumn(table_->column) + 1));
    return combineIds(own, 0x4348494c44ull);
}

void Context::loadChildSize(WidgetId id, ChildScrollState& scroll)
{
    scroll.loaded = true;
    const String section = childStateSection(id);
    // NaN fails both comparisons, so it is rejected with the rest.
    const double width = windowState_.getNumber(section, "size_w", 0.0);
    const double height = windowState_.getNumber(section, "size_h", 0.0);
    if (width > 0.0 && width <= 1.0e6) scroll.size.x = static_cast<float>(width);
    if (height > 0.0 && height <= 1.0e6) scroll.size.y = static_cast<float>(height);
}

bool Context::beginChild(StringView idText, const ChildOptions& options)
{
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    if (!window || !drawList) return false;
    // A table of this window or popup: the child goes in one of its cells.
    const bool inCell = tableActive_ && table_->container == tableContainer();
    if (inCell && !table_->cellShown) return false;
    const WidgetId id = childWidgetId(idText);
    ChildScrollState* scroll = childScrolls_.find(id);
    const float padding = theme_.padding;
    const float strip = options.hideScrollbar ? 0.0f : theme_.scrollbarWidth * 0.65f;
    const bool resizeX = options.resizeX && !options.autoWidth;
    const bool resizeY = options.resizeY && !options.autoHeight;
    const bool saved = options.saveSize && (resizeX || resizeY);
    if (saved)
    {
        if (!scroll)
        {
            childScrolls_.put(id, ChildScrollState());
            scroll = childScrolls_.find(id);
        }
        if (scroll)
        {
            scroll->save = true;
            if (!scroll->loaded) loadChildSize(id, *scroll);
        }
    }

    float resolvedWidth = options.width > 0.0f ? options.width : calcItemWidth();
    layout_.nextItemWidth = 0.0f;
    float height = options.height > 0.0f ? options.height : availableHeight();
    if (options.autoHeight)
    {
        height = scaledWidgetHeight() + padding * 2.0f;
        if (scroll && scroll->measured)
            height = ceilf(scroll->contentHeight) + padding * 2.0f + scroll->barHeight;
        height = larger(height, options.minimumSize.y);
        if (options.maximumSize.y > 0.0f && height > options.maximumSize.y)
            height = options.maximumSize.y;
    }
    if (scroll && resizeX && scroll->size.x > 0.0f) resolvedWidth = scroll->size.x;
    if (scroll && resizeY && scroll->size.y > 0.0f) height = scroll->size.y;
    const float least = scaledWidgetHeight() + padding * 2.0f;
    if (saved && scroll)
    {
        // The limits may have changed since the size was written.
        if (resizeX && scroll->size.x > 0.0f)
        {
            resolvedWidth = larger(resolvedWidth, least);
            if (options.minimumSize.x > resolvedWidth) resolvedWidth = options.minimumSize.x;
            if (options.maximumSize.x > 0.0f && resolvedWidth > options.maximumSize.x)
                resolvedWidth = options.maximumSize.x;
        }
        if (resizeY && scroll->size.y > 0.0f)
        {
            height = larger(height, least);
            if (options.minimumSize.y > height) height = options.minimumSize.y;
            if (options.maximumSize.y > 0.0f && height > options.maximumSize.y)
                height = options.maximumSize.y;
        }
    }
    if (options.autoWidth)
    {
        if (scroll && scroll->measured)
            resolvedWidth = ceilf(scroll->contentWidth) + padding * 2.0f +
                            (scroll->contentHeight > height - padding * 2.0f ? strip : 0.0f);
        resolvedWidth = larger(resolvedWidth, least);
        if (options.minimumSize.x > resolvedWidth) resolvedWidth = options.minimumSize.x;
        if (options.maximumSize.x > 0.0f && resolvedWidth > options.maximumSize.x)
            resolvedWidth = options.maximumSize.x;
    }
    if (!(resolvedWidth > 0.0f) || !(height > 0.0f)) return false;

    Rect outer(layout_.cursor.x, layout_.cursor.y, resolvedWidth, height);
    const bool otherContainer = tableActive_ && !inCell;
    const Rect parentClip = otherContainer ? tableFrameClip() : contentClip();
    if (scroll && (resizeX || resizeY))
    {
        ChildOptions edges = options;
        edges.resizeX = resizeX;
        edges.resizeY = resizeY;
        dragChildEdges(*scroll, id, edges, outer, parentClip);
    }
    const bool fillsCell =
            inCell && outer.right() >= tableColumnX(table_->column) +
                                               tableColumnWidth(table_->column) - 0.5f;
    const Rect shown = intersect(outer, parentClip);
    if (shown.width <= 0.0f || shown.height <= 0.0f)
    {
        if (inCell)
        {
            fillEdgeSet_ = fillsCell;
            fillEdge_ = outer.right();
        }
        advanceLayout(outer);
        return false;
    }
    if (!scroll)
    {
        childScrolls_.put(id, ChildScrollState());
        scroll = childScrolls_.find(id);
    }
    if (!scroll) return false;

    const float fullWidth = outer.width - padding * 2.0f;
    const float fullHeight = outer.height - padding * 2.0f;
    bool vertical = scroll->contentHeight > fullHeight;
    const bool horizontal = options.scrollX &&
            scroll->contentWidth - fullWidth + (vertical ? strip : 0.0f) > 0.5f;
    if (horizontal && scroll->contentHeight > fullHeight - strip) vertical = true;
    scroll->barHeight = horizontal ? strip : 0.0f;
    const Rect content(outer.x + padding, outer.y + padding, fullWidth - (vertical ? strip : 0.0f),
            larger(fullHeight - scroll->barHeight, 0.0f));
    if (content.width <= 0.0f || content.height <= 0.0f) return false;
    const float maximumY = larger(scroll->contentHeight - content.height, 0.0f);
    const float maximumX = horizontal ? larger(scroll->contentWidth - content.width, 0.0f) : 0.0f;
    scroll->offset = clamp(scroll->offset, 0.0f, maximumY);
    scroll->offsetX = clamp(scroll->offsetX, 0.0f, maximumX);
    if (vertical && !options.hideScrollbar)
        dragScrollbar(Rect(content.right(), content.y, strip, content.height), parentClip,
                combineIds(id, 0x5343524f4c4cull), scroll->contentHeight, scroll->offset);
    if (horizontal && !options.hideScrollbar)
        dragScrollbar(Rect(content.x, content.bottom(), content.width, strip), parentClip,
                combineIds(id, 0x5343524f4c4c58ull), scroll->contentWidth, scroll->offsetX, true);
    const bool inTable = inCell || tableBase_ > 0;
    // The tables around it take wheelX before this runs, so they are told for the next frame.
    if (inTable && maximumX > 0.0f && pointerOver(shown))
    {
        const int around = tableActive_ ? tableDepth_ + 1 : tableBase_;
        for (int i = 0; i < around; ++i)
            if (TableScrollState* table = tableScrolls_.find(tables_[i].id))
                table->innerWheelFrame = frameNumber_;
    }
    float* sideways = maximumX > 0.0f ? sidewaysWheel() : nullptr;
    const bool wheel = ownWheelArea(id, inTable ? shown : outer,
                               static_cast<uint32_t>(childStack_.size()),
                               maximumY > 0.0f || sideways) &&
                       pointerOver(shown);
    if (wheel && sideways)
    {
        scroll->offsetX = clamp(scroll->offsetX - *sideways * scaledWidgetHeight(), 0.0f, maximumX);
        *sideways = 0.0f;
    }
    if (wheel && maximumY > 0.0f && pointer_.wheelY != 0.0f)
    {
        scroll->offset = clamp(scroll->offset - pointer_.wheelY * scaledWidgetHeight(), 0.0f, maximumY);
        pointer_.wheelY = 0.0f;
    }

    drawList->addRectFilled(outer, theme_.panelColor, parentClip);
    if (options.border) drawList->addRect(outer, theme_.borderColor, parentClip);
    ChildState state;
    state.parentLayout = layout_;
    state.outer = outer;
    state.content = content;
    state.parentClip = parentClip;
    state.id = id;
    state.border = options.border;
    state.dockDepth = static_cast<uint32_t>(dockPanelStack_.size());
    state.scrollX = scroll->offsetX;
    state.scrollsX = options.scrollX;
    state.autoWidth = options.autoWidth;
    state.hideScrollbar = options.hideScrollbar;
    state.inTable = inTable;
    state.clip = intersect(content, parentClip);
    state.inCell = inCell;
    state.fillsCell = fillsCell;
    // The child is a fresh container: what is open around it waits for endChild.
    state.hadTable = tableActive_;
    state.hadPropertyRow = propertyRowActive_;
    state.tableDepth = tableDepth_;
    state.tableBase = tableBase_;
    if (propertyRowActive_) state.propertyRow = propertyRow_;
    if (tableActive_)
    {
        tableBase_ = tableDepth_ + 1;
        tableActive_ = false;
        tableOrder_ = nullptr;
    }
    propertyRowActive_ = false;
    childStack_.push_back(state);
    const uint32_t button = buttonIndex(PointerButton::Left);
    if (pointer_.pressed[button] && focusPath_.size() + 1u == childStack_.size() &&
            pointerPressedIn(intersect(state.outer, state.parentClip), button))
        focusPath_.push_back(id);
    const WidgetId parentId = idStack_.empty() ? InvalidWidgetId : idStack_.back();
    idStack_.push_back(combineIds(parentId, id));
    const float left = content.x - scroll->offsetX;
    layout_.origin = Vec2(left, content.y);
    layout_.cursor = Vec2(left, content.y - scroll->offset);
    layout_.baseOriginX = left;
    layout_.lastItem = Rect();
    layout_.hasLastItem = false;
    layout_.hasExtent = false;
    layout_.fitRight = left;
    if (scopes_) openScope(ScopeChild, idText);
    return true;
}

void Context::endChild()
{
    if (scopes_ && !closeScope(ScopeChild)) return;
    if (childStack_.empty()) return;
    // What was left open inside a child that set something aside ends with it.
    if (childStack_.back().hadTable || childStack_.back().hadPropertyRow)
    {
        while (tableActive_) endTable();
        if (propertyRowActive_) endPropertyRow();
    }
    const ChildState state = childStack_.back();
    ChildScrollState* scroll = childScrolls_.find(state.id);
    const float offset = scroll ? scroll->offset : 0.0f;
    float bottom = state.content.y - offset;
    if (layout_.hasLastItem)
    {
        bottom = larger(bottom, layout_.lastItem.y + layout_.lastItem.height);
        bottom = larger(bottom, layout_.lineTop + layout_.lineHeight);
    }
    if (layout_.hasExtent) bottom = larger(bottom, layout_.contentExtent.y);
    const float contentHeight = larger(bottom + offset - state.content.y, 0.0f);
    if (scroll)
    {
        DrawList* drawList = currentDrawList();
        const float strip = theme_.scrollbarWidth * 0.65f;
        const float maximumY = larger(contentHeight - state.content.height, 0.0f);
        scroll->contentHeight = contentHeight;
        scroll->measured = true;
        if (scroll->request >= 0.0f) scroll->offset = scroll->request;
        scroll->request = -1.0f;
        scroll->offset = clamp(scroll->offset, 0.0f, maximumY);
        if (maximumY > 0.0f && !state.hideScrollbar && drawList)
            drawScrollbar(*drawList,
                    Rect(state.outer.right() - theme_.padding - strip, state.content.y, strip,
                            state.content.height),
                    state.parentClip, contentHeight, scroll->offset, false,
                    combineIds(state.id, 0x5343524f4c4cull));
        if (state.scrollsX || state.autoWidth)
        {
            const float width = larger(layout_.fitRight + state.scrollX - state.content.x, 0.0f);
            scroll->contentWidth = width;
        }
        if (state.scrollsX)
        {
            const float maximumX = larger(scroll->contentWidth - state.content.width, 0.0f);
            if (scroll->requestX >= 0.0f) scroll->offsetX = scroll->requestX;
            scroll->requestX = -1.0f;
            scroll->offsetX = clamp(scroll->offsetX, 0.0f, maximumX);
            if (scroll->barHeight > 0.0f && maximumX > 0.0f && drawList)
                drawScrollbar(*drawList,
                        Rect(state.content.x, state.content.bottom(), state.content.width, strip),
                        state.parentClip, scroll->contentWidth, scroll->offsetX, true,
                        combineIds(state.id, 0x5343524f4c4c58ull));
        }
    }
    childStack_.pop_back();
    if (!idStack_.empty()) idStack_.pop_back();
    layout_ = state.parentLayout;
    if (state.hadPropertyRow)
    {
        propertyRow_ = state.propertyRow;
        propertyRowActive_ = true;
    }
    if (state.hadTable)
    {
        tableActive_ = true;
        tableDepth_ = state.tableDepth;
        tableBase_ = state.tableBase;
        table_ = &tables_[tableDepth_];
        tableOrder_ = table_->style.reorderable && table_->columns <= TableOrderState::kMaxColumns
                              ? tableOrders_.find(table_->id)
                              : nullptr;
        if (state.inCell)
        {
            fillEdgeSet_ = state.fillsCell;
            fillEdge_ = state.outer.right();
        }
    }
    advanceLayout(state.outer);
}

bool Context::beginDockSpace(StringView idText, const Rect& bounds)
{
    WindowState* window = currentWindow();
    if (!window) return false;
    return beginDockSpaceInternal(idText, contentRect(bounds), contentClip());
}

bool Context::beginDockSpace(StringView idText)
{
    return beginDockSpace(idText, 0.0f);
}

bool Context::beginDockSpace(StringView idText, float topInset)
{
    WindowState* window = currentWindow();
    if (!window) return false;
    const Rect viewport(0.0f, 0.0f, frame_.displaySize.x, frame_.displaySize.y);
    const float titleHeight = window->showTitleBar ? scaledTitleBarHeight() : 0.0f;
    const float inset = topInset > 0.0f ? topInset : 0.0f;
    const float clientHeight = window->bounds.height - titleHeight;
    const Rect client(window->bounds.x, window->bounds.y + titleHeight + inset,
            window->bounds.width, clientHeight > inset ? clientHeight - inset : 0.0f);
    return beginDockSpaceInternal(idText, client, intersect(client, viewport));
}

// ─────────────────────────────────────────────────────────────────────────────
//  Dock arrangement in the state file
//
//  One section per window and dock space, with one list of titles per slot plus
//  which of them is the tab on top (a file from before the window was part of
//  the name, [dock:editor], is read when the new section is not there yet):
//
//    [dock:host/editor]
//    left_width=180
//    tabs_left=Hierarchy|Assets
//    selected_left=Assets
//
//  A title the file remembers for a slot but which the application did not draw
//  this run (a panel the user closed) keeps its place; a title drawn in another
//  slot has been dragged, and moves.
// ─────────────────────────────────────────────────────────────────────────────

struct DockSlotName
{
    DockSlot slot;
    const char* key; // name the slot is stored under
};

// One entry per DockSlot: the state file never holds a slot number.
const DockSlotName kDockSlotNames[] = {
    { DockSlot::Left, "left" },
    { DockSlot::Center, "center" },
    { DockSlot::Right, "right" },
    { DockSlot::Bottom, "bottom" },
};

String dockKey(const char* prefix, const char* slotName)
{
    String key = prefix;
    key.append(slotName);
    return key;
}

// A title that would break the "a|b" list or the ini line itself is not stored.
bool dockTitleStorable(StringView title)
{
    if (title.empty()) return false;
    for (StringView::size_type i = 0; i < title.size(); ++i)
        if (title[i] == '|' || title[i] == '\n' || title[i] == '\r') return false;
    return true;
}

void dockAppendTitle(String& list, StringView title)
{
    if (!list.empty()) list.push_back('|');
    list.append(title.data(), title.size());
}

// Next title of an "a|b" list, advancing @p start past it; an empty view once
// the list is exhausted.
StringView dockListNext(const String& list, String::size_type& start)
{
    while (start < list.size())
    {
        String::size_type end = start;
        while (end < list.size() && list[end] != '|') ++end;
        const StringView entry(list.data() + start, end - start);
        start = end + 1;
        if (!entry.empty()) return entry;
    }
    return StringView();
}

bool dockListHas(const String& list, StringView title)
{
    if (list.empty() || title.empty()) return false;
    String::size_type start = 0;
    for (StringView entry = dockListNext(list, start); !entry.empty();
            entry = dockListNext(list, start))
        if (entry == title) return true;
    return false;
}

bool dockDrawnHas(const ct::Vector<String>& drawn, StringView title)
{
    for (const String& candidate: drawn)
        if (StringView(candidate.data(), candidate.size()) == title) return true;
    return false;
}

bool Context::beginDockSpaceInternal(StringView idText, const Rect& outer, const Rect& clip)
{
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    if (!window || !drawList || activeDockSpace_ != InvalidWidgetId || !dockPanelStack_.empty() ||
            outer.width <= 0.0f || outer.height <= 0.0f || intersect(outer, clip).width <= 0.0f ||
            intersect(outer, clip).height <= 0.0f)
        return false;

    const WidgetId id = combineIds(makeWidgetId(idText), 0x444f434b53504143ull);
    DockSpaceState* dockSpace = dockSpaces_.find(id);
    if (!dockSpace)
    {
        DockSpaceState state;
        state.name = window->key;
        state.name.push_back('/');
        state.name.append(idText.data(), idText.size());
        const String section = dockStateSection(state.name);
        // Names of older files: with the whole title of a "###id" window, and without the window.
        String titled = window->title;
        titled.push_back('/');
        titled.append(idText.data(), idText.size());
        const String legacies[] = { dockStateSection(titled), dockStateSection(idText) };
        for (const String& legacy: legacies)
        {
            if (section.empty() || legacy.empty()) continue;
            const char* keys[] = { "left_width", "right_width", "bottom_height" };
            for (const char* key: keys)
                if (windowState_.get(section, key).empty() &&
                        !windowState_.get(legacy, key).empty())
                    windowState_.put(section, key, windowState_.get(legacy, key));
            for (const DockSlotName& slotName: kDockSlotNames)
            {
                const String tabsKey = dockKey("tabs_", slotName.key);
                const String selectedKey = dockKey("selected_", slotName.key);
                const String* listKeys[] = { &tabsKey, &selectedKey };
                for (const String* key: listKeys)
                    if (windowState_.get(section, key->c_str()).empty() &&
                            !windowState_.get(legacy, key->c_str()).empty())
                        windowState_.put(section, key->c_str(),
                                windowState_.get(legacy, key->c_str()));
            }
        }
        state.sizeFromState[0] = !windowState_.get(section, "left_width").empty();
        state.sizeFromState[1] = !windowState_.get(section, "right_width").empty();
        state.sizeFromState[2] = !windowState_.get(section, "bottom_height").empty();
        state.leftWidth =
                static_cast<float>(windowState_.getNumber(section, "left_width", state.leftWidth));
        state.rightWidth = static_cast<float>(
                windowState_.getNumber(section, "right_width", state.rightWidth));
        state.bottomHeight = static_cast<float>(
                windowState_.getNumber(section, "bottom_height", state.bottomHeight));
        dockSpaces_.put(id, state);
        dockSpace = dockSpaces_.find(id);
    }
    if (!dockSpace) return false;

    dockSpace->bounds = outer;
    dockSpace->clip = clip;
    const DockLimits limits = fitDockSizes(*dockSpace);
    const float minimumCenter = limits.minimumCenter;
    const float minimumSide = limits.minimumSide;
    const float minimumBottom = limits.minimumBottom;
    const float bottomMaximum = limits.bottomMaximum;

    drawList->addRectFilled(outer, theme_.panelColor, clip);
    drawList->addRect(outer, theme_.borderColor, clip);

    const float splitterThickness = 5.0f;
    const Rect leftRegion = dockSlotBounds(*dockSpace, DockSlot::Left);
    const Rect rightRegion = dockSlotBounds(*dockSpace, DockSlot::Right);
    const Rect bottomRegion = dockSlotBounds(*dockSpace, DockSlot::Bottom);
    const Rect leftSplitter(leftRegion.x + leftRegion.width - splitterThickness * 0.5f, outer.y,
            splitterThickness, outer.height - dockSpace->usedBottom);
    const Rect rightSplitter(rightRegion.x - splitterThickness * 0.5f, outer.y, splitterThickness,
            outer.height - dockSpace->usedBottom);
    const Rect bottomSplitter(outer.x, bottomRegion.y - splitterThickness * 0.5f, outer.width,
            splitterThickness);
    const WidgetId leftId = combineIds(id, 0x4c454654ull);
    const WidgetId rightId = combineIds(id, 0x5249474854ull);
    const WidgetId bottomId = combineIds(id, 0x424f54544f4dull);
    const uint32_t leftButton = buttonIndex(PointerButton::Left);
    const WidgetId splitterIds[] = { leftId, rightId, bottomId };
    const Rect splitters[] = { leftSplitter, rightSplitter, bottomSplitter };
    for (uint32_t splitter = 0u; splitter < 3u; ++splitter)
    {
        const Rect visible = intersect(splitters[splitter], clip);
        const bool hovered = pointerOver(visible);
        if (pointerPressedIn(visible, leftButton) && activeWidget_ == InvalidWidgetId)
            activeWidget_ = splitterIds[splitter];
        if (activeWidget_ == splitterIds[splitter])
        {
            if (pointer_.down[leftButton] || pointer_.pressed[leftButton])
            {
                if (splitter == 0u)
                {
                    dockSpace->usedLeft = clamp(pointer_.position.x - outer.x, minimumSide,
                            outer.width - minimumCenter - dockSpace->usedRight);
                    dockSpace->leftWidth = dockSpace->usedLeft;
                }
                else if (splitter == 1u)
                {
                    dockSpace->usedRight = clamp(outer.x + outer.width - pointer_.position.x,
                            minimumSide, outer.width - minimumCenter - dockSpace->usedLeft);
                    dockSpace->rightWidth = dockSpace->usedRight;
                }
                else
                {
                    dockSpace->usedBottom = clamp(outer.y + outer.height - pointer_.position.y,
                            minimumBottom, bottomMaximum);
                    dockSpace->bottomHeight = dockSpace->usedBottom;
                }
            }
            if (pointer_.released[leftButton]) activeWidget_ = InvalidWidgetId;
        }
        drawList->addRectFilled(splitters[splitter],
                hovered || activeWidget_ == splitterIds[splitter] ? theme_.focusColor
                                                                  : theme_.borderColor,
                clip);
    }

    activeDockSpace_ = id;
    if (scopes_) openScope(ScopeDockSpace, idText);
    return true;
}

Context::DockLimits Context::fitDockSizes(DockSpaceState& dockSpace) const
{
    const float minimumCenter =
            dockSpace.bounds.width < 352.0f ? dockSpace.bounds.width * (160.0f / 352.0f) : 160.0f;
    const float minimumSide =
            dockSpace.bounds.width < 352.0f ? dockSpace.bounds.width * (96.0f / 352.0f) : 96.0f;
    float left = dockSpace.leftWidth;
    float right = dockSpace.rightWidth;
    const float maximumSide = dockSpace.bounds.width - minimumCenter - minimumSide;
    if (left < minimumSide) left = minimumSide;
    if (right < minimumSide) right = minimumSide;
    if (maximumSide > minimumSide)
    {
        if (left > maximumSide) left = maximumSide;
        if (right > maximumSide) right = maximumSide;
    }
    else
    {
        left = minimumSide;
        right = minimumSide;
    }
    const float sideBudget = dockSpace.bounds.width - minimumCenter;
    if (left + right > sideBudget)
    {
        right = sideBudget - left;
        if (right < minimumSide)
        {
            right = minimumSide;
            left = sideBudget - minimumSide;
        }
    }
    dockSpace.usedLeft = left;
    dockSpace.usedRight = right;
    const float minimumBottom = dockSpace.bounds.height < scaledWidgetHeight() * 5.0f
                                        ? dockSpace.bounds.height * 0.4f
                                        : scaledWidgetHeight() * 2.0f;
    const float maximumBottom =
            dockSpace.bounds.height - (dockSpace.bounds.height < scaledWidgetHeight() * 5.0f
                                                      ? dockSpace.bounds.height * 0.6f
                                                      : scaledWidgetHeight() * 3.0f);
    const float bottomMaximum = maximumBottom > minimumBottom ? maximumBottom : minimumBottom;
    dockSpace.usedBottom = clamp(dockSpace.bottomHeight, minimumBottom, bottomMaximum);
    DockLimits limits;
    limits.minimumCenter = minimumCenter;
    limits.minimumSide = minimumSide;
    limits.minimumBottom = minimumBottom;
    limits.bottomMaximum = bottomMaximum;
    return limits;
}

void Context::endDockSpace()
{
    if (scopes_ && !closeScope(ScopeDockSpace)) return;
    if (activeDockSpace_ == InvalidWidgetId || !dockPanelStack_.empty()) return;
    DockSpaceState* dockSpace = dockSpaces_.find(activeDockSpace_);
    if (dockSpace)
    {
        bool leaving = false;
        for (ct::Vector<DockTabState>::size_type i = 0u; i < dockSpace->tabs.size(); ++i)
            if (dockSpace->tabs[i].lastSeenFrame + 1u < frameNumber_ || dockSpace->tabs[i].closed)
                leaving = true;
        if (leaving) captureDockArrangement(*dockSpace);
        for (ct::Vector<DockTabState>::size_type i = 0u; i < dockSpace->tabs.size();)
        {
            const bool dropped = dockSpace->tabs[i].lastSeenFrame + 1u < frameNumber_;
            if (dropped || dockSpace->tabs[i].closed)
                dockSpace->tabs.erase(dockSpace->tabs.begin() + i);
            else
                ++i;
        }
        for (uint32_t slot = 0u; slot < 4u; ++slot)
        {
            bool selectedExists = false;
            for (ct::Vector<DockTabState>::size_type i = 0u; i < dockSpace->tabs.size(); ++i)
            {
                if (dockSlotIndex(dockSpace->tabs[i].slot) == slot &&
                        dockSpace->tabs[i].id == dockSpace->selected[slot])
                {
                    selectedExists = true;
                    break;
                }
            }
            if (!selectedExists) dockSpace->selected[slot] = InvalidWidgetId;
        }
        advanceLayout(dockSpace->bounds);
    }
    activeDockSpace_ = InvalidWidgetId;
}

void Context::setDockSizes(float leftWidth, float rightWidth, float bottomHeight)
{
    DockSpaceState* dockSpace =
            activeDockSpace_ != InvalidWidgetId ? dockSpaces_.find(activeDockSpace_) : nullptr;
    if (!dockSpace) return;
    if (leftWidth > 0.0f && !dockSpace->sizeFromState[0]) dockSpace->leftWidth = leftWidth;
    if (rightWidth > 0.0f && !dockSpace->sizeFromState[1]) dockSpace->rightWidth = rightWidth;
    if (bottomHeight > 0.0f && !dockSpace->sizeFromState[2]) dockSpace->bottomHeight = bottomHeight;
    fitDockSizes(*dockSpace);
}

void Context::fitDockTabs(DockSpaceState& dockSpace, uint32_t slotIndex, const Rect& strip)
{
    float total = 0.0f;
    int count = 0;
    for (ct::Vector<DockTabState>::size_type i = 0u; i < dockSpace.tabs.size(); ++i)
    {
        DockTabState& tab = dockSpace.tabs[i];
        if (dockSlotIndex(tab.slot) != slotIndex) continue;
        tab.width = measureText(theme_.font, visibleLabel(tab.title), scaledFontSize()).width +
                    theme_.windowPadding * 2.0f + (tab.closable ? strip.height * 0.55f : 0.0f);
        total += tab.width;
        ++count;
    }
    float maximum = 0.0f;
    if (total > strip.width && count > 0)
    {
        // the widest ones give way first, down to a width where the title can still be told
        float limit = strip.width / static_cast<float>(count);
        for (int pass = 0; pass < count; ++pass)
        {
            float narrow = 0.0f;
            int wide = 0;
            for (ct::Vector<DockTabState>::size_type i = 0u; i < dockSpace.tabs.size(); ++i)
            {
                const DockTabState& tab = dockSpace.tabs[i];
                if (dockSlotIndex(tab.slot) != slotIndex) continue;
                if (tab.width > limit) ++wide;
                else
                    narrow += tab.width;
            }
            const float next = wide > 0 ? (strip.width - narrow) / static_cast<float>(wide) : limit;
            if (next <= limit + 0.01f) break;
            limit = next;
        }
        const float least = strip.height * 2.5f;
        if (limit < least) limit = least;
        total = 0.0f;
        for (ct::Vector<DockTabState>::size_type i = 0u; i < dockSpace.tabs.size(); ++i)
        {
            DockTabState& tab = dockSpace.tabs[i];
            if (dockSlotIndex(tab.slot) != slotIndex) continue;
            if (tab.width > limit) tab.width = limit;
            total += tab.width;
        }
        maximum = total > strip.width + 0.5f ? total - strip.width : 0.0f;
    }

    float scroll = dockSpace.tabScroll[slotIndex];
    if (maximum > 0.0f && activeWidget_ == InvalidWidgetId && pointerOver(intersect(strip, contentClip())))
    {
        float& wheel = pointer_.wheelX != 0.0f ? pointer_.wheelX : pointer_.wheelY;
        scroll -= wheel * strip.height * 2.0f;
        wheel = 0.0f;
    }
    const WidgetId selected = dockSpace.selected[slotIndex];
    if (selected != dockSpace.tabShown[slotIndex] || maximum != dockSpace.tabMaximumScroll[slotIndex])
    {
        float at = 0.0f;
        for (ct::Vector<DockTabState>::size_type i = 0u; i < dockSpace.tabs.size(); ++i)
        {
            const DockTabState& tab = dockSpace.tabs[i];
            if (dockSlotIndex(tab.slot) != slotIndex) continue;
            if (tab.id == selected)
            {
                if (at + tab.width > scroll + strip.width) scroll = at + tab.width - strip.width;
                if (at < scroll) scroll = at;
                break;
            }
            at += tab.width;
        }
    }
    dockSpace.tabShown[slotIndex] = selected;
    dockSpace.tabMaximumScroll[slotIndex] = maximum;
    dockSpace.tabScroll[slotIndex] = clamp(scroll, 0.0f, maximum);
}

bool Context::beginDockPanel(StringView title, DockSlot slot, bool* open)
{
    if (activeDockSpace_ == InvalidWidgetId || !dockPanelStack_.empty() || (open && !*open))
        return false;
    if (static_cast<uint32_t>(slot) > static_cast<uint32_t>(DockSlot::Bottom))
        slot = DockSlot::Center;
    DockSpaceState* dockSpace = dockSpaces_.find(activeDockSpace_);
    DrawList* drawList = currentDrawList();
    if (!dockSpace || !drawList) return false;

    const WidgetId id = combineIds(activeDockSpace_, hashText(title));
    DockTabState* tabState = nullptr;
    for (ct::Vector<DockTabState>::size_type i = 0u; i < dockSpace->tabs.size(); ++i)
    {
        if (dockSpace->tabs[i].id == id)
        {
            tabState = &dockSpace->tabs[i];
            break;
        }
    }
    if (!tabState)
    {
        DockTabState tab;
        tab.id = id;
        tab.title = String(title.data(), title.size());
        const StringView key = idLabel(title);
        tab.key = String(key.data(), key.size());
        tab.slot = storedDockSlot(dockSpace->name, tab.key, slot);
        dockSpace->tabs.push_back(tab);
        tabState = &dockSpace->tabs.back();
        if (storedDockTabOnTop(dockSpace->name, tabState->slot, tabState->key))
            dockSpace->selected[dockSlotIndex(tabState->slot)] = id;
    }
    tabState->lastSeenFrame = frameNumber_;
    tabState->closable = open != nullptr;
    if (tabState->title.size() != title.size() ||
            memcmp(tabState->title.data(), title.data(), title.size()) != 0)
        tabState->title = String(title.data(), title.size());
    // O X desta tab foi clicado: o fecho chega à aplicação pelo ponteiro do próprio painel.
    if (tabState->closeRequested)
    {
        tabState->closeRequested = false;
        tabState->closed = true;
        if (open) *open = false;
        if (dockSpace->selected[dockSlotIndex(tabState->slot)] == id)
            dockSpace->selected[dockSlotIndex(tabState->slot)] = InvalidWidgetId;
        return false;
    }
    const DockSlot resolvedSlot = tabState->slot;
    const uint32_t slotIndex = dockSlotIndex(resolvedSlot);
    if (dockSpace->selected[slotIndex] == InvalidWidgetId) dockSpace->selected[slotIndex] = id;

    const Rect region = dockSlotBounds(*dockSpace, resolvedSlot);
    const Rect clip = contentClip();
    if (region.width <= 0.0f || region.height <= scaledWidgetHeight()) return false;
    if (dockSpace->regionFrame[slotIndex] != frameNumber_)
    {
        dockSpace->regionFrame[slotIndex] = frameNumber_;
        drawList->addRectFilled(region, theme_.inputBg, clip);
        drawList->addRect(region, theme_.borderColor, clip);
    }

    int tabCount = 0;
    for (ct::Vector<DockTabState>::size_type i = 0u; i < dockSpace->tabs.size(); ++i)
    {
        if (dockSpace->tabs[i].slot == resolvedSlot) ++tabCount;
    }
    const Rect tabBar(region.x, region.y, region.width, scaledWidgetHeight());
    const bool tabBarVisible = tabCount != 1 || !dockSpace->tabBarHidden[slotIndex];
    const float hiddenTabBarHeight = 10.0f;
    const bool drawTabBar = dockSpace->tabBarFrame[slotIndex] != frameNumber_;
    if (drawTabBar)
    {
        dockSpace->tabBarFrame[slotIndex] = frameNumber_;
        if (!tabBarVisible)
        {
            const Rect hiddenTabBar(region.x, region.y, region.width, hiddenTabBarHeight);
            const Rect showTabButton(region.x, region.y, scaledWidgetHeight(), hiddenTabBarHeight);
            const WidgetId showTabId =
                    combineIds(activeDockSpace_, 0x53484f57544142ull + slotIndex);
            const bool hovered = itemHovered(showTabButton, clip, showTabId);
            if (itemClicked(showTabButton, clip, showTabId, false))
                dockSpace->tabBarHidden[slotIndex] = false;
            drawList->addRectFilled(hiddenTabBar, theme_.buttonBackground, clip);
            drawList->addRectFilled(showTabButton,
                    hovered ? theme_.buttonHovered : theme_.buttonBackground, clip);
            drawList->addLine(Vec2(hiddenTabBar.x, hiddenTabBar.y + hiddenTabBar.height - 1.0f),
                    Vec2(hiddenTabBar.x + hiddenTabBar.width,
                            hiddenTabBar.y + hiddenTabBar.height - 1.0f),
                    theme_.borderColor, clip);
            const float arrowSize = showTabButton.height * 0.28f;
            const Vec2 arrow[] = { Vec2(showTabButton.x + showTabButton.width * 0.5f - arrowSize,
                                           showTabButton.y + showTabButton.height * 0.58f),
                Vec2(showTabButton.x + showTabButton.width * 0.5f + arrowSize,
                        showTabButton.y + showTabButton.height * 0.58f),
                Vec2(showTabButton.x + showTabButton.width * 0.5f,
                        showTabButton.y + showTabButton.height * 0.36f) };
            drawList->addPolygonFilled(Span<const Vec2>(arrow), theme_.buttonText, clip);
        }
        else
        {
            const float tabListWidth = tabBar.height;
            const Rect tabListButton(tabBar.x + tabBar.width - tabListWidth, tabBar.y, tabListWidth,
                    tabListWidth);
            const float tabRight = tabListButton.x;
            drawList->addRectFilled(tabBar, theme_.panelColor, clip);
            drawList->addLine(Vec2(tabBar.x, tabBar.bottom() - 1.0f),
                    Vec2(tabBar.right(), tabBar.bottom() - 1.0f), theme_.borderColor, clip);
            const Rect strip(tabBar.x, tabBar.y, tabRight > tabBar.x ? tabRight - tabBar.x : 0.0f, tabBar.height);
            const Rect stripClip = intersect(strip, clip);
            fitDockTabs(*dockSpace, slotIndex, strip);
            float tabX = strip.x - dockSpace->tabScroll[slotIndex];
            for (ct::Vector<DockTabState>::size_type i = 0u; i < dockSpace->tabs.size(); ++i)
            {
                DockTabState& candidate = dockSpace->tabs[i];
                if (candidate.slot != resolvedSlot) continue;
                const TextMetrics metrics =
                        measureText(theme_.font, visibleLabel(candidate.title), scaledFontSize());
                const float closeSize = candidate.closable ? tabBar.height * 0.55f : 0.0f;
                const float tabWidth = candidate.width;
                const Rect tab(tabX, tabBar.y, tabWidth, tabBar.height);
                const Rect closeButton(tab.x + tab.width - closeSize - theme_.windowPadding * 0.35f,
                        tab.y + (tab.height - closeSize) * 0.5f, closeSize, closeSize);
                const bool hovered = itemHovered(tab, stripClip, candidate.id);
                const WidgetId closeId = combineIds(candidate.id, 0x444f434b434c4f53ull);
                // O botão de fechar continua a ser tratado enquanto é dono do press.
                const bool closeVisible =
                        candidate.closable && (hovered || activeWidget_ == closeId);
                const bool closeHovered = closeVisible && itemHovered(closeButton, stripClip, closeId);
                if (closeVisible && itemClicked(closeButton, stripClip, closeId, false))
                {
                    if (candidate.id == id && open)
                    {
                        candidate.closed = true;
                        *open = false;
                    }
                    else
                    {
                        candidate.closeRequested = true;
                    }
                    if (dockSpace->selected[slotIndex] == candidate.id)
                        dockSpace->selected[slotIndex] = InvalidWidgetId;
                    tabX += tabWidth;
                    continue;
                }
                const bool pressedHere =
                        pointerPressedIn(intersect(tab, stripClip), buttonIndex(PointerButton::Left)) &&
                        activeWidget_ == InvalidWidgetId;
                if (pressedHere)
                {
                    activeWidget_ = candidate.id;
                    dockDragSpace_ = activeDockSpace_;
                    dockDragTab_ = candidate.id;
                    dockDragStart_ = pointer_.pressedPosition[buttonIndex(PointerButton::Left)];
                }
                const float dragX = pointer_.position.x - dockDragStart_.x;
                const float dragY = pointer_.position.y - dockDragStart_.y;
                const bool draggingTab =
                        dockDragSpace_ == activeDockSpace_ && dockDragTab_ == candidate.id &&
                        activeWidget_ == candidate.id && (dragX * dragX + dragY * dragY >= dragThreshold_ * dragThreshold_);
                if (draggingTab)
                {
                    DockSlot target = candidate.slot;
                    for (uint32_t targetIndex = 0u; targetIndex < 4u; ++targetIndex)
                    {
                        const DockSlot targetSlot = static_cast<DockSlot>(targetIndex);
                        if (contains(dockSlotBounds(*dockSpace, targetSlot), pointer_.position))
                        {
                            target = targetSlot;
                            break;
                        }
                    }
                    const Rect targetBounds = dockSlotBounds(*dockSpace, target);
                    WindowState* window = currentWindow();
                    if (window)
                    {
                        const Color preview(theme_.focusColor.r, theme_.focusColor.g,
                                theme_.focusColor.b, 145u);
                        window->overlayDrawList.addRectFilled(targetBounds, preview, clip);
                        window->overlayDrawList.addRect(targetBounds, theme_.focusColor, clip,
                                2.0f);
                    }
                    if (pointer_.released[buttonIndex(PointerButton::Left)])
                    {
                        const uint32_t targetIndex = dockSlotIndex(target);
                        dockSpace->tabs[i].slot = target;
                        dockSpace->selected[targetIndex] = candidate.id;
                        activeWidget_ = InvalidWidgetId;
                        dockDragSpace_ = InvalidWidgetId;
                        dockDragTab_ = InvalidWidgetId;
                    }
                }
                else if (itemClicked(tab, stripClip, candidate.id, false))
                {
                    dockSpace->selected[slotIndex] = candidate.id;
                    focusedWidget_ = activeDockSpace_;
                    dockDragSpace_ = InvalidWidgetId;
                    dockDragTab_ = InvalidWidgetId;
                }
                const bool selected = dockSpace->selected[slotIndex] == candidate.id;
                if (selected || hovered)
                    drawList->addRectFilled(tab,
                            selected ? theme_.inputBg : theme_.selectableHovered, stripClip);
                if (selected)
                    drawList->addRectFilled(Rect(tab.x + 4.0f, tab.bottom() - 2.0f,
                                                    tab.width > 8.0f ? tab.width - 8.0f : 0.0f,
                                                    2.0f),
                            theme_.focusColor, stripClip);
                const Rect titleClip = intersect(stripClip,
                        Rect(tab.x, tab.y,
                                candidate.closable
                                        ? (closeButton.x > tab.x ? closeButton.x - tab.x : 0.0f)
                                        : tab.width,
                                tab.height));
                drawText(*drawList, theme_.font, visibleLabel(candidate.title),
                        Vec2(tab.x + theme_.windowPadding,
                                tab.y + (tab.height - metrics.height) * 0.5f),
                        scaledFontSize(),
                        selected || hovered ? theme_.buttonText : theme_.textDisabled, titleClip);
                if (closeVisible)
                {
                    if (closeHovered)
                        drawList->addRectFilled(closeButton, theme_.buttonHovered, stripClip);
                    const float cx = closeButton.x + closeButton.width * 0.5f;
                    const float cy = closeButton.y + closeButton.height * 0.5f;
                    const float radius = closeButton.height * 0.2f;
                    const Color color = closeHovered ? theme_.buttonText : theme_.textDisabled;
                    drawList->addLine(Vec2(cx - radius, cy - radius),
                            Vec2(cx + radius, cy + radius), color, stripClip);
                    drawList->addLine(Vec2(cx + radius, cy - radius),
                            Vec2(cx - radius, cy + radius), color, stripClip);
                }
                tabX += tabWidth;
            }

            const WidgetId tabListId =
                    combineIds(activeDockSpace_, 0x5441424c495354ull + slotIndex);
            const bool tabListHovered = itemHovered(tabListButton, clip, tabListId);
            if (itemClicked(tabListButton, clip, tabListId, false))
                dockSpace->tabListOpen[slotIndex] = !dockSpace->tabListOpen[slotIndex];
            if (tabListHovered || dockSpace->tabListOpen[slotIndex])
                drawList->addRectFilled(Rect(tabListButton.x + 3.0f, tabListButton.y + 3.0f,
                                                tabListButton.width - 6.0f,
                                                tabListButton.height - 6.0f),
                        theme_.buttonHovered, clip);
            const float arrowSize = tabListButton.height * 0.14f;
            const Vec2 arrow[] = { Vec2(tabListButton.x + tabListButton.width * 0.5f - arrowSize,
                                           tabListButton.y + tabListButton.height * 0.42f),
                Vec2(tabListButton.x + tabListButton.width * 0.5f + arrowSize,
                        tabListButton.y + tabListButton.height * 0.42f),
                Vec2(tabListButton.x + tabListButton.width * 0.5f,
                        tabListButton.y + tabListButton.height * 0.64f) };
            const Color arrowColor = tabListHovered || dockSpace->tabListOpen[slotIndex]
                                             ? theme_.buttonText
                                             : theme_.textDisabled;
            drawList->addLine(arrow[0], arrow[2], arrowColor, clip);
            drawList->addLine(arrow[2], arrow[1], arrowColor, clip);

            const float requestedPopupWidth = theme_.menuMinWidth;
            const float popupWidth =
                    requestedPopupWidth < region.width ? requestedPopupWidth : region.width;
            const Rect tabListPopup(tabListButton.x + tabListButton.width - popupWidth,
                    tabListButton.y + tabListButton.height, popupWidth,
                    tabBar.height * static_cast<float>(tabCount + (tabCount == 1 ? 1 : 0)));
            if (dockSpace->tabListOpen[slotIndex] &&
                    pointer_.pressed[buttonIndex(PointerButton::Left)] &&
                    !contains(tabListButton,
                            pointer_.pressedPosition[buttonIndex(PointerButton::Left)]) &&
                    !contains(tabListPopup,
                            pointer_.pressedPosition[buttonIndex(PointerButton::Left)]))
                dockSpace->tabListOpen[slotIndex] = false;
            if (dockSpace->tabListOpen[slotIndex] && tabCount > 0)
            {
                WindowState* window = currentWindow();
                if (window)
                {
                    dockTabListOpen_ = true;
                    dockTabListBounds_ = tabListPopup;
                    dockTabListItemsSubmitted_ = true;
                    window->overlayDrawList.addRectFilled(tabListPopup, theme_.menuBg, clip);
                    window->overlayDrawList.addRect(tabListPopup, theme_.menuBorder, clip);
                    int row = 0;
                    for (ct::Vector<DockTabState>::size_type i = 0u; i < dockSpace->tabs.size();
                            ++i)
                    {
                        const DockTabState& candidate = dockSpace->tabs[i];
                        if (candidate.slot != resolvedSlot) continue;
                        const Rect item(tabListPopup.x,
                                tabListPopup.y + tabBar.height * static_cast<float>(row),
                                tabListPopup.width, tabBar.height);
                        const WidgetId itemId = combineIds(candidate.id, 0x5441424c495354ull);
                        const bool hovered = itemHovered(item, clip, itemId);
                        if (itemClicked(item, clip, itemId, false))
                        {
                            dockSpace->selected[slotIndex] = candidate.id;
                            dockSpace->tabListOpen[slotIndex] = false;
                        }
                        const bool selected = dockSpace->selected[slotIndex] == candidate.id;
                        if (selected || hovered)
                            window->overlayDrawList.addRectFilled(item,
                                    selected ? theme_.selectableSelected : theme_.menuItemHover,
                                    clip);
                        const TextMetrics metrics = measureText(theme_.font,
                                visibleLabel(candidate.title), scaledFontSize());
                        drawText(window->overlayDrawList, theme_.font,
                                visibleLabel(candidate.title),
                                Vec2(item.x + theme_.menuItemPadX,
                                        item.y + (item.height - metrics.height) * 0.5f),
                                scaledFontSize(), theme_.menuItemText, clip);
                        ++row;
                    }
                    if (tabCount == 1)
                    {
                        const Rect hideItem(tabListPopup.x, tabListPopup.y + tabBar.height,
                                tabListPopup.width, tabBar.height);
                        const WidgetId hideId =
                                combineIds(activeDockSpace_, 0x48494445544142ull + slotIndex);
                        const bool hovered = itemHovered(hideItem, clip, hideId);
                        if (itemClicked(hideItem, clip, hideId, false))
                        {
                            dockSpace->tabBarHidden[slotIndex] = true;
                            dockSpace->tabListOpen[slotIndex] = false;
                        }
                        if (hovered)
                            window->overlayDrawList.addRectFilled(hideItem, theme_.menuItemHover,
                                    clip);
                        const StringView hideText("Hide tab bar");
                        const TextMetrics metrics =
                                measureText(theme_.font, hideText, scaledFontSize());
                        drawText(window->overlayDrawList, theme_.font, hideText,
                                Vec2(hideItem.x + theme_.menuItemPadX,
                                        hideItem.y + (hideItem.height - metrics.height) * 0.5f),
                                scaledFontSize(), theme_.menuItemText, clip);
                    }
                    dockTabListItemsSubmitted_ = false;
                }
            }
        }
    }

    if (dockSpace->selected[slotIndex] != id || dockSpace->contentFrame[slotIndex] == frameNumber_)
        return false;
    dockSpace->contentFrame[slotIndex] = frameNumber_;
    DockPanelState panel;
    panel.parentLayout = layout_;
    const float contentTop = region.y + (tabBarVisible ? scaledWidgetHeight() : hiddenTabBarHeight);
    panel.content = Rect(region.x + theme_.padding, contentTop + theme_.padding,
            region.width - theme_.padding * 2.0f,
            region.height - (tabBarVisible ? scaledWidgetHeight() : hiddenTabBarHeight) -
                    theme_.padding * 2.0f);
    panel.id = id;
    if (panel.content.width <= 0.0f || panel.content.height <= 0.0f) return false;
    dockPanelStack_.push_back(panel);
    const WidgetId parentId = idStack_.empty() ? InvalidWidgetId : idStack_.back();
    idStack_.push_back(combineIds(parentId, id));
    layout_.origin = Vec2(panel.content.x, panel.content.y);
    layout_.cursor = layout_.origin;
    layout_.baseOriginX = panel.content.x;
    layout_.lastItem = Rect();
    layout_.hasLastItem = false;
    layout_.hasExtent = false;
    if (scopes_) openScope(ScopeDockPanel, title);
    return true;
}

void Context::endDockPanel()
{
    if (scopes_ && !closeScope(ScopeDockPanel)) return;
    if (dockPanelStack_.empty()) return;
    const DockPanelState panel = dockPanelStack_.back();
    dockPanelStack_.pop_back();
    if (!idStack_.empty()) idStack_.pop_back();
    layout_ = panel.parentLayout;
}

bool Context::beginVirtualList(StringView idText, int itemCount, float itemHeight, float height,
        int& firstVisible, int& lastVisible, bool border, float width)
{
    firstVisible = 0;
    lastVisible = 0;
    if (itemCount < 0 || itemHeight <= 0.0f || !beginChild(idText, height, border, width))
        return false;

    const ChildState& child = childStack_.back();
    ChildScrollState* scroll = childScrolls_.find(child.id);
    if (!scroll)
    {
        endChild();
        return false;
    }

    const float contentHeight = static_cast<float>(itemCount) * itemHeight;
    const float maximumScroll =
            contentHeight > child.content.height ? contentHeight - child.content.height : 0.0f;
    if (scroll->offset > maximumScroll)
    {
        scroll->offset = maximumScroll;
        layout_.cursor.y = child.content.y - scroll->offset;
    }

    int first = static_cast<int>(scroll->offset / itemHeight);
    int last = static_cast<int>((scroll->offset + child.content.height) / itemHeight) + 1;
    // The arrows need a row to go to above the first whole one.
    if (navEnabled_ && first > 0 && static_cast<float>(first) * itemHeight >= scroll->offset) --first;
    firstVisible = first < itemCount ? first : itemCount;
    lastVisible = last < itemCount ? last : itemCount;

    VirtualListState state;
    state.childId = child.id;
    state.content = child.content;
    state.itemCount = itemCount;
    state.itemHeight = itemHeight;
    state.scrollOffset = scroll->offset;
    state.first = firstVisible;
    virtualListStack_.push_back(state);
    if (scopes_) openScope(ScopeVirtualList, idText);
    return true;
}

Rect Context::virtualListItemRect(int itemIndex) const
{
    if (virtualListStack_.empty()) return Rect();
    const VirtualListState& state = virtualListStack_.back();
    if (itemIndex < 0 || itemIndex >= state.itemCount) return Rect();
    float top = static_cast<float>(itemIndex) * state.itemHeight;
    float height = state.itemHeight;
    if (state.variable)
    {
        const VirtualHeights* list = virtualHeights_.find(state.childId);
        if (!list || static_cast<ct::Vector<float>::size_type>(itemIndex) >= list->heights.size())
            return Rect();
        top = static_cast<float>(list->sum(itemIndex));
        height = list->heights[static_cast<ct::Vector<float>::size_type>(itemIndex)];
    }
    return Rect(state.content.x - layout_.origin.x,
            state.content.y - layout_.origin.y + top - state.scrollOffset, state.content.width,
            height);
}

void Context::endVirtualList()
{
    if (scopes_ && !closeScope(ScopeVirtualList)) return;
    if (virtualListStack_.empty()) return;
    const VirtualListState state = virtualListStack_.back();
    virtualListStack_.pop_back();
    if (childStack_.empty() || childStack_.back().id != state.childId) return;

    float total = static_cast<float>(state.itemCount) * state.itemHeight;
    if (state.variable)
    {
        const VirtualHeights* list = virtualHeights_.find(state.childId);
        total = list ? static_cast<float>(list->sum(static_cast<int>(list->heights.size()))) : 0.0f;
    }
    layout_.lastItem = Rect(state.content.x, state.content.y - state.scrollOffset + total,
            state.content.width, 0.0f);
    layout_.hasLastItem = true;
    endChild();
}

double Context::VirtualHeights::sum(int count) const
{
    double total = 0.0;
    for (int i = count; i > 0; i &= i - 1)
        total += tree[static_cast<ct::Vector<double>::size_type>(i - 1)];
    return total;
}

void Context::VirtualHeights::set(int index, float height)
{
    const ct::Vector<float>::size_type at = static_cast<ct::Vector<float>::size_type>(index);
    const double delta = static_cast<double>(height) - static_cast<double>(heights[at]);
    if (delta == 0.0) return;
    heights[at] = height;
    const int count = static_cast<int>(heights.size());
    for (int i = index + 1; i <= count; i += i & -i)
        tree[static_cast<ct::Vector<double>::size_type>(i - 1)] += delta;
}

void Context::VirtualHeights::append(float height)
{
    const int i = static_cast<int>(heights.size()) + 1;
    const double node = static_cast<double>(height) + sum(i - 1) - sum(i - (i & -i));
    heights.push_back(height);
    tree.push_back(node);
}

void Context::VirtualHeights::rebuild()
{
    const int count = static_cast<int>(heights.size());
    tree.assign(heights.size(), 0.0);
    for (int i = 1; i <= count; ++i)
    {
        tree[static_cast<ct::Vector<double>::size_type>(i - 1)] +=
                heights[static_cast<ct::Vector<float>::size_type>(i - 1)];
        const int up = i + (i & -i);
        if (up <= count)
            tree[static_cast<ct::Vector<double>::size_type>(up - 1)] +=
                    tree[static_cast<ct::Vector<double>::size_type>(i - 1)];
    }
}

int Context::VirtualHeights::find(double offset) const
{
    const int count = static_cast<int>(heights.size());
    int index = 0;
    int bit = 1;
    while (bit <= count / 2) bit *= 2;
    for (; bit > 0; bit /= 2)
    {
        if (index + bit > count) continue;
        const double node = tree[static_cast<ct::Vector<double>::size_type>(index + bit - 1)];
        if (node <= offset)
        {
            index += bit;
            offset -= node;
        }
    }
    return index;
}

static float itemHeightOf(Context::ItemHeightFn height, int index, void* user)
{
    const float value = height(index, user);
    if (!(value > 0.0f)) return 0.0f;
    return value < 1.0e6f ? value : 1.0e6f;
}

bool Context::beginVirtualList(StringView idText, int itemCount, ItemHeightFn itemHeight,
        void* user, float height, int& firstVisible, int& lastVisible, bool border, float width)
{
    firstVisible = 0;
    lastVisible = 0;
    if (itemCount < 0 || !itemHeight) return false;
    const WidgetId childId = childWidgetId(idText);
    if (!beginChild(idText, height, border, width)) return false;
    ChildScrollState* scroll = childScrolls_.find(childId);
    VirtualHeights* list = virtualHeights_.find(childId);
    if (scroll && !list)
    {
        virtualHeights_.put(childId, VirtualHeights());
        list = virtualHeights_.find(childId);
    }
    if (!scroll || !list)
    {
        endChild();
        return false;
    }

    const ct::Vector<float>::size_type count = static_cast<ct::Vector<float>::size_type>(itemCount);
    if (list->stale)
    {
        list->heights.clear();
        list->heights.reserve(count);
        for (int i = 0; i < itemCount; ++i)
            list->heights.push_back(itemHeightOf(itemHeight, i, user));
        list->rebuild();
        list->stale = false;
    }
    // The tree of the first items does not change when the tail is cut.
    if (list->heights.size() > count)
    {
        list->heights.resize(count);
        list->tree.resize(count);
    }
    while (list->heights.size() < count)
        list->append(itemHeightOf(itemHeight, static_cast<int>(list->heights.size()), user));

    const Rect content = childStack_.back().content;
    const float view = content.height;
    float offset = scroll->offset;
    const int anchor = list->find(offset);
    const double into = static_cast<double>(offset) - list->sum(anchor);
    // The one before as well: the arrows may step onto it.
    if (anchor > 0 && anchor <= itemCount)
        list->set(anchor - 1, itemHeightOf(itemHeight, anchor - 1, user));
    double bottom = list->sum(anchor);
    for (int i = anchor; i < itemCount && bottom <= list->sum(anchor) + into + view; ++i)
    {
        list->set(i, itemHeightOf(itemHeight, i, user));
        bottom += list->heights[static_cast<ct::Vector<float>::size_type>(i)];
    }
    if (anchor < itemCount)
    {
        const double own = list->heights[static_cast<ct::Vector<float>::size_type>(anchor)];
        offset = static_cast<float>(list->sum(anchor) + (into < own ? into : own));
    }
    const float total = static_cast<float>(list->sum(itemCount));
    offset = clamp(offset, 0.0f, larger(total - view, 0.0f));
    scroll->offset = offset;
    layout_.cursor.y = content.y - offset;

    int first = list->find(offset);
    int last = list->find(static_cast<double>(offset) + view);
    if (last < itemCount) ++last;
    if (navEnabled_ && first > 0 && list->sum(first) >= offset) --first;
    firstVisible = first < itemCount ? first : itemCount;
    lastVisible = last < itemCount ? last : itemCount;

    VirtualListState state;
    state.childId = childId;
    state.content = content;
    state.itemCount = itemCount;
    state.itemHeight = 0.0f;
    state.scrollOffset = offset;
    state.first = firstVisible;
    state.variable = true;
    virtualListStack_.push_back(state);
    if (scopes_) openScope(ScopeVirtualList, idText);
    return true;
}

void Context::invalidateVirtualList(StringView idText)
{
    if (!currentWindow()) return;
    if (VirtualHeights* list = virtualHeights_.find(childWidgetId(idText))) list->stale = true;
}

bool Context::beginVirtualTable(StringView idText, int rowCount, int columns, float rowHeight,
        float height, int& firstVisibleRow, int& lastVisibleRow, bool border, float width)
{
    firstVisibleRow = 0;
    lastVisibleRow = 0;
    if (columns <= 0 || !beginVirtualList(idText, rowCount, rowHeight, height, firstVisibleRow,
                                lastVisibleRow, border, width))
        return false;

    VirtualTableState state;
    state.childId = virtualListStack_.back().childId;
    state.columns = columns;
    virtualTableStack_.push_back(state);
    if (scopes_) openScope(ScopeVirtualTable, idText);
    return true;
}

bool Context::beginVirtualTable(StringView idText, int rowCount, Span<const float> columnWeights,
        float rowHeight, float height, int& firstVisibleRow, int& lastVisibleRow, bool border,
        float width)
{
    if (columnWeights.empty()) return false;
    float totalWeight = 0.0f;
    for (Span<const float>::size_type i = 0u; i < columnWeights.size(); ++i)
    {
        if (columnWeights[i] <= 0.0f) return false;
        totalWeight += columnWeights[i];
    }
    if (totalWeight <= 0.0f ||
            !beginVirtualTable(idText, rowCount, static_cast<int>(columnWeights.size()), rowHeight,
                    height, firstVisibleRow, lastVisibleRow, border, width))
        return false;

    VirtualTableState& state = virtualTableStack_.back();
    state.columnWeights.reserve(columnWeights.size());
    for (Span<const float>::size_type i = 0u; i < columnWeights.size(); ++i)
        state.columnWeights.push_back(columnWeights[i]);
    state.totalColumnWeight = totalWeight;
    return true;
}

Rect Context::virtualTableCellRect(int row, int column) const
{
    if (virtualTableStack_.empty() || virtualListStack_.empty()) return Rect();
    const VirtualTableState& table = virtualTableStack_.back();
    if (table.childId != virtualListStack_.back().childId || column < 0 || column >= table.columns)
        return Rect();

    const Rect rowRect = virtualListItemRect(row);
    if (rowRect.width <= 0.0f || rowRect.height <= 0.0f) return Rect();
    float cellX = rowRect.x;
    if (!table.columnWeights.empty() && table.totalColumnWeight > 0.0f)
    {
        for (int index = 0; index < column; ++index)
        {
            cellX += rowRect.width *
                     table.columnWeights[static_cast<ct::Vector<float>::size_type>(index)] /
                     table.totalColumnWeight;
        }
    }
    else
    {
        cellX += rowRect.width * static_cast<float>(column) / static_cast<float>(table.columns);
    }
    const float width =
            column + 1 == table.columns
                    ? rowRect.x + rowRect.width - cellX
                    : (!table.columnWeights.empty() && table.totalColumnWeight > 0.0f
                                      ? rowRect.width *
                                                table.columnWeights[static_cast<
                                                        ct::Vector<float>::size_type>(column)] /
                                                table.totalColumnWeight
                                      : rowRect.width / static_cast<float>(table.columns));
    return Rect(cellX, rowRect.y, width, rowRect.height);
}

void Context::endVirtualTable()
{
    if (scopes_ && !closeScope(ScopeVirtualTable)) return;
    if (virtualTableStack_.empty()) return;
    const VirtualTableState state = virtualTableStack_.back();
    virtualTableStack_.pop_back();
    if (virtualListStack_.empty() || virtualListStack_.back().childId != state.childId) return;
    endVirtualList();
}

bool Context::beginVirtualTree(StringView idText, int rowCount, float rowHeight, float height,
        int& firstVisibleRow, int& lastVisibleRow, bool border, float width)
{
    firstVisibleRow = 0;
    lastVisibleRow = 0;
    if (!beginVirtualList(idText, rowCount, rowHeight, height, firstVisibleRow, lastVisibleRow,
                border, width))
        return false;

    VirtualTreeState state;
    state.childId = virtualListStack_.back().childId;
    virtualTreeStack_.push_back(state);
    if (scopes_) openScope(ScopeVirtualTree, idText);
    return true;
}

Rect Context::virtualTreeItemRect(int row, int depth, float indentWidth) const
{
    if (virtualTreeStack_.empty() || virtualListStack_.empty() || depth < 0 || indentWidth < 0.0f ||
            virtualTreeStack_.back().childId != virtualListStack_.back().childId)
        return Rect();

    const Rect rowRect = virtualListItemRect(row);
    const float indentation = static_cast<float>(depth) * indentWidth;
    if (rowRect.width <= indentation || rowRect.height <= 0.0f) return Rect();
    return Rect(rowRect.x + indentation, rowRect.y, rowRect.width - indentation, rowRect.height);
}

void Context::endVirtualTree()
{
    if (scopes_ && !closeScope(ScopeVirtualTree)) return;
    if (virtualTreeStack_.empty()) return;
    const VirtualTreeState state = virtualTreeStack_.back();
    virtualTreeStack_.pop_back();
    if (virtualListStack_.empty() || virtualListStack_.back().childId != state.childId) return;
    endVirtualList();
}

void Context::TableState::reset()
{
    parentLayout = LayoutState();
    bounds = Rect();
    id = InvalidWidgetId;
    columns = 0;
    column = -1;
    rowY = 0.0f;
    rowHeight = 0.0f;
    columnWeights.clear();
    resizableColumnWeights = nullptr;
    totalColumnWeight = 0.0f;
    columnVisible.clear();
    columnFlags.clear();
    indent = 0.0f;
    cellShown = false;
    outerClip = Rect();
    outerBottom = 0.0f;
    container = 0u;
    nested = false;
    hasOuterBottom = false;
    fillsCell = false;
    innerHovered = false;
    headerHoveredColumn = -1;
    contentY = 0.0f;
    frozenHeight = 0.0f;
    offsetY = 0.0f;
    barStrip = 0.0f;
    contentWidths.clear();
    userWidths.clear();
    freezeRows = 0;
    viewHeight = 0.0f;
    scrollY = false;
    contentWidth = 0.0f;
    offsetX = 0.0f;
    pinWidth = 0.0f;
    barStripH = 0.0f;
    freezeCols = 0;
    scrollX = false;
    style = TableStyle();
    row = 0;
    fixedWidths.clear();
    fixedSum = 0.0f;
    stretchWeight = 0.0f;
    stretchCount = 0;
    overflows = false;
}

uint32_t Context::tableContainer() const
{
    return (static_cast<uint32_t>(popupContentDepth_) << 8u) |
           (static_cast<uint32_t>(popupContentIndex_ + 1) << 2u) | (comboContentOpen_ ? 2u : 0u) |
           (tooltipOpen_ ? 1u : 0u);
}

bool Context::beginTable(StringView idText, int columns, float width)
{
    if (!currentWindow() || columns <= 0 || propertyRowActive_) return false;
    // Inside a table only a submitted cell can hold another one.
    TableState* outer = tableActive_ ? table_ : nullptr;
    if (outer && (tableDepth_ + 1 >= kMaxTableDepth || !outer->cellShown)) return false;
    // Tables set aside by a child keep their slots.
    if (!outer && tableBase_ >= kMaxTableDepth) return false;
    const uint32_t container = tableContainer();
    const bool inCell = outer && outer->container == container;
    float cellRight = 0.0f;
    bool asked = false;
    if (inCell)
    {
        cellRight = tableColumnX(outer->column) + tableColumnWidth(outer->column);
        asked = layout_.nextItemWidth > 0.0f ||
                (layout_.itemWidthDepth > 0 && layout_.itemWidthStack[layout_.itemWidthDepth - 1] > 0.0f);
    }
    float resolvedWidth = width;
    // In a cell it is the column that is filled, even where a plain item would go further.
    if (width <= 0.0f)
        resolvedWidth = inCell && !asked ? cellRight - layout_.cursor.x : calcItemWidth();
    if (resolvedWidth <= 0.0f) return false;

    const WidgetId parentId = idStack_.empty() ? InvalidWidgetId : idStack_.back();
    WidgetId id = combineIds(parentId, combineIds(makeWidgetId(idText), 0x5441424c45ull));
    Rect outerClip;
    float outerBottom = 0.0f;
    bool hasOuterBottom = false;
    if (outer)
    {
        // Tables of the same name in two cells are two tables.
        const uint64_t cell =
                (static_cast<uint64_t>(outer->row + 1) << 16u) |
                static_cast<uint64_t>(tableModelColumn(outer->column) + 1);
        id = combineIds(id, cell);
        if (inCell)
        {
            outerClip = contentClip();
            hasOuterBottom = outer->scrollY || outer->hasOuterBottom;
            outerBottom = outer->scrollY ? outer->bounds.y + outer->viewHeight - outer->barStripH
                                         : outer->outerBottom;
        }
        table_ = &tables_[++tableDepth_];
        tableOrder_ = nullptr;
    }
    else
    {
        tableDepth_ = tableBase_;
        table_ = &tables_[tableDepth_];
        tableOrder_ = nullptr;
    }
    table_->reset();
    table_->container = container;
    table_->nested = inCell;
    table_->outerClip = outerClip;
    table_->outerBottom = outerBottom;
    table_->hasOuterBottom = hasOuterBottom;
    table_->fillsCell = inCell && layout_.cursor.x + resolvedWidth >= cellRight - 0.5f;
    table_->parentLayout = layout_;
    table_->bounds = Rect(layout_.cursor.x, layout_.cursor.y, resolvedWidth, 0.0f);
    table_->contentWidth = resolvedWidth;
    table_->id = id;
    table_->columns = columns;
    table_->rowY = layout_.cursor.y;
    // A linha só começa na primeira célula: o ++ dela deixa-a em 0.
    table_->row = -1;
    tableActive_ = true;
    idStack_.push_back(table_->id);
    if (scopes_) openScope(ScopeTable, idText);
    return true;
}

bool Context::beginTable(StringView idText, Span<const float> columnWeights, float width)
{
    if (columnWeights.empty()) return false;
    float totalWeight = 0.0f;
    for (Span<const float>::size_type i = 0u; i < columnWeights.size(); ++i)
    {
        if (columnWeights[i] <= 0.0f) return false;
        totalWeight += columnWeights[i];
    }
    if (totalWeight <= 0.0f || !beginTable(idText, static_cast<int>(columnWeights.size()), width))
        return false;

    table_->columnWeights.clear();
    table_->columnWeights.reserve(columnWeights.size());
    for (Span<const float>::size_type i = 0u; i < columnWeights.size(); ++i)
        table_->columnWeights.push_back(columnWeights[i]);
    table_->totalColumnWeight = totalWeight;
    return true;
}

bool Context::beginTable(StringView idText, Span<const float> columnWeights,
        Span<const bool> columnVisible, float width)
{
    if (columnVisible.size() != columnWeights.size()) return false;
    if (!beginTable(idText, columnWeights, width)) return false;
    applyColumnVisibility(columnVisible, Span<const unsigned>());
    if (table_->totalColumnWeight <= 0.0f)
    {
        endTable();
        return false;
    }
    return true;
}

bool Context::beginTable(StringView idText, Span<const float> columnWeights,
        Span<const bool> columnVisible, const TableStyle& style, float width)
{
    if (columnVisible.size() != columnWeights.size()) return false;
    if (!beginTable(idText, columnWeights, width)) return false;
    applyColumnVisibility(columnVisible, style.columnFlags);
    if (table_->totalColumnWeight <= 0.0f)
    {
        endTable();
        return false;
    }
    configureTable(style);
    return true;
}

// The columns have their weights; a NoHide column stays whatever visible says.
void Context::applyColumnVisibility(Span<const bool> visible, Span<const unsigned> flags)
{
    table_->columnVisible.clear();
    table_->columnVisible.reserve(visible.size());
    table_->totalColumnWeight = 0.0f;
    for (Span<const bool>::size_type i = 0u; i < visible.size(); ++i)
    {
        const bool shown = visible[i] ||
                           (i < flags.size() && (flags[i] & TableColumnFlags::NoHide) != 0u);
        table_->columnVisible.push_back(shown ? 1u : 0u);
        if (shown && i < table_->columnWeights.size())
            table_->totalColumnWeight += table_->columnWeights[i];
    }
}

bool Context::tableColumnVisibility(Span<bool> visible)
{
    if (!tableActive_ || table_->column >= 0 || table_->row >= 0 ||
            visible.size() != static_cast<Span<bool>::size_type>(table_->columns))
        return false;
    if (!tableDefaultsApplied_.find(table_->id))
    {
        bool wanted = false;
        for (int i = 0; i < table_->columns; ++i)
        {
            const unsigned flags = tableColumnFlags(i);
            if ((flags & TableColumnFlags::DefaultHide) == 0u ||
                    (flags & TableColumnFlags::NoHide) != 0u)
                continue;
            visible[static_cast<Span<bool>::size_type>(i)] = false;
            wanted = true;
        }
        // Without flags there is nothing to remember, and a later call may still bring them.
        if (wanted) tableDefaultsApplied_.put(table_->id, static_cast<uint8_t>(1u));
    }
    if (table_->columnWeights.empty())
        table_->columnWeights.assign(static_cast<ct::Vector<float>::size_type>(table_->columns), 1.0f);
    applyColumnVisibility(Span<const bool>(visible.data(), visible.size()),
            Span<const unsigned>(table_->columnFlags.data(), table_->columnFlags.size()));
    if (!table_->fixedWidths.empty())
    {
        measureFixedColumns();
        const float needed = table_->fixedSum +
                             static_cast<float>(table_->stretchCount) * scaledWidgetHeight();
        if (table_->scrollX)
            table_->contentWidth =
                    larger(larger(needed, table_->style.innerWidth), table_->bounds.width);
        else
            table_->overflows = needed > table_->bounds.width + 0.5f;
    }
    if (table_->scrollX)
    {
        table_->pinWidth = 0.0f;
        for (int i = 0; i < table_->freezeCols; ++i) table_->pinWidth += tableColumnWidth(i);
    }
    return true;
}

unsigned Context::tableColumnFlags(int model) const
{
    if (model < 0 || static_cast<ct::Vector<unsigned>::size_type>(model) >= table_->columnFlags.size())
        return TableColumnFlags::None;
    return table_->columnFlags[static_cast<ct::Vector<unsigned>::size_type>(model)];
}

float Context::tablePadding(float padding) const
{
    return table_->style.noPadding ? 0.0f : padding;
}

int Context::tableVisibleColumnCount() const
{
    if (table_->columnVisible.empty()) return table_->columns;
    int count = 0;
    for (ct::Vector<uint8_t>::size_type i = 0u; i < table_->columnVisible.size(); ++i)
        if (table_->columnVisible[i] != 0u) ++count;
    return count;
}

int Context::tableHoveredColumn() const
{
    if (table_->headerHoveredColumn < 0 && tableActive_ && table_->style.contextMenuInBody &&
            !table_->innerHovered)
        return tableModelColumn(tableBodyColumn());
    return tableModelColumn(table_->headerHoveredColumn);
}

// The display column under the pointer anywhere in the rows submitted so far.
int Context::tableBodyColumn() const
{
    if (table_->column < 0) return -1;
    float bottom = table_->bounds.y + table_->viewHeight - table_->barStripH;
    if (!table_->scrollY)
    {
        float rowHeight = tableMinimumRowHeight();
        if (table_->rowHeight > rowHeight) rowHeight = table_->rowHeight;
        if (layout_.hasLastItem)
        {
            const float itemHeight = layout_.lastItem.y + layout_.lastItem.height - table_->rowY;
            if (itemHeight > rowHeight) rowHeight = itemHeight;
        }
        bottom = table_->rowY + rowHeight;
    }
    const Rect body(table_->bounds.x, table_->bounds.y, table_->bounds.width,
            bottom > table_->bounds.y ? bottom - table_->bounds.y : 0.0f);
    if (!pointerOver(intersect(body, tableFrameClip()))) return -1;
    return tableColumnAtX(pointer_.position.x);
}

bool Context::beginTable(StringView idText, Span<float> columnWeights, float width)
{
    if (columnWeights.empty()) return false;
    if (!beginTable(idText, Span<const float>(columnWeights.data(), columnWeights.size()), width))
        return false;
    table_->resizableColumnWeights = columnWeights.data();
    return true;
}

bool Context::beginTable(StringView idText, int columns, const TableStyle& style, float width)
{
    if (!beginTable(idText, columns, width)) return false;
    configureTable(style);
    return true;
}

bool Context::beginTable(StringView idText, Span<const float> columnWeights,
        const TableStyle& style, float width)
{
    if (!beginTable(idText, columnWeights, width)) return false;
    configureTable(style);
    return true;
}

bool Context::beginTable(StringView idText, Span<float> columnWeights, const TableStyle& style,
        float width)
{
    if (!beginTable(idText, columnWeights, width)) return false;
    configureTable(style);
    return true;
}

void Context::configureTable(const TableStyle& style)
{
    table_->style = style;
    table_->columnFlags.clear();
    table_->columnFlags.reserve(style.columnFlags.size());
    for (Span<const unsigned>::size_type i = 0u; i < style.columnFlags.size(); ++i)
        table_->columnFlags.push_back(style.columnFlags[i]);
    // The span belongs to the caller; only the copy is read from here on.
    table_->style.columnFlags = Span<const unsigned>();
    table_->fixedWidths.clear();
    for (Span<const float>::size_type i = 0u;
            i < style.columnWidths.size() && i < static_cast<Span<const float>::size_type>(table_->columns);
            ++i)
    {
        const float width = style.columnWidths[i];
        table_->fixedWidths.push_back(width > 0.0f && width < 1.0e6f ? width : 0.0f);
    }
    table_->style.columnWidths = Span<const float>();
    const bool fixed = !table_->fixedWidths.empty();
    if (fixed)
        while (table_->fixedWidths.size() < static_cast<ct::Vector<float>::size_type>(table_->columns))
            table_->fixedWidths.push_back(0.0f);
    // As larguras deste frame são as que as células pediram no anterior.
    if (style.sizingFixedFit)
    {
        const ct::Vector<float>* stored = tableFitWidths_.find(table_->id);
        table_->contentWidths.assign(static_cast<ct::Vector<float>::size_type>(table_->columns),
                0.0f);
        if (stored)
        {
            for (ct::Vector<float>::size_type i = 0u;
                    i < stored->size() && i < table_->contentWidths.size(); ++i)
                table_->contentWidths[i] = (*stored)[i];
        }
    }
    if (style.sizingFixedFit || fixed)
    {
        const ct::Vector<float>* user = tableUserWidths_.find(table_->id);
        table_->userWidths.assign(static_cast<ct::Vector<float>::size_type>(table_->columns), 0.0f);
        if (user)
        {
            for (ct::Vector<float>::size_type i = 0u;
                    i < user->size() && i < table_->userWidths.size(); ++i)
                table_->userWidths[i] = (*user)[i];
        }
    }
    else
        table_->userWidths.clear();
    loadTableOrder(style);
    measureFixedColumns();
    beginTableScroll(style);
}

void Context::beginTableScroll(const TableStyle& style)
{
    table_->scrollY = false;
    table_->freezeRows = 0;
    table_->viewHeight = 0.0f;
    table_->offsetY = 0.0f;
    table_->contentY = 0.0f;
    table_->frozenHeight = 0.0f;
    table_->scrollX = false;
    table_->offsetX = 0.0f;
    table_->pinWidth = 0.0f;
    table_->barStripH = 0.0f;
    table_->freezeCols = 0;
    table_->contentWidth = table_->bounds.width;
    const bool wantsY = style.scrollY && style.height > 0.0f;
    // What the columns need at the least, 0 without fixed widths.
    const float needed =
            table_->fixedWidths.empty()
                    ? 0.0f
                    : table_->fixedSum +
                              static_cast<float>(table_->stretchCount) * scaledWidgetHeight();
    const float inner = larger(needed, style.innerWidth);
    const bool wantsX = style.scrollX && inner > table_->bounds.width;
    table_->overflows = !style.scrollX && needed > table_->bounds.width + 0.5f;
    if (!wantsY && !wantsX) return;
    TableScrollState* scroll = tableScrolls_.find(table_->id);
    if (!scroll)
    {
        tableScrolls_.put(table_->id, TableScrollState());
        scroll = tableScrolls_.find(table_->id);
        if (!scroll) return;
    }

    if (wantsX)
    {
        table_->scrollX = true;
        table_->contentWidth = inner;
        table_->freezeCols = style.freezeCols > 0 ? style.freezeCols : 0;
        if (table_->freezeCols > table_->columns) table_->freezeCols = table_->columns;
        for (int i = 0; i < table_->freezeCols; ++i) table_->pinWidth += tableColumnWidth(i);
    }

    float maximumScroll = 0.0f;
    if (wantsY)
    {
        table_->scrollY = true;
        table_->freezeRows = style.freezeRows >= 0 ? style.freezeRows : 1;
        table_->viewHeight = style.height;
        table_->bounds.height = style.height;
        const bool hidden = style.hideScrollbar;
        const float bottomBar =
                table_->scrollX && !hidden ? theme_.scrollbarWidth * 0.65f : 0.0f;
        const float scrolledHeight = style.height - scroll->frozenHeight - bottomBar;
        maximumScroll = scroll->contentHeight > scrolledHeight
                                ? scroll->contentHeight - scrolledHeight
                                : 0.0f;
        scroll->offsetY = clamp(scroll->offsetY, 0.0f, maximumScroll);
        const float barWidth = theme_.scrollbarWidth * 0.65f;
        const bool hasBar = maximumScroll > 0.0f && !hidden;
        if (hasBar)
        {
            table_->barStrip = barWidth + theme_.padding * 0.5f;
            table_->bounds.width -= table_->barStrip;
            if (!table_->scrollX)
            {
                table_->contentWidth = table_->bounds.width;
                table_->overflows = needed > table_->bounds.width + 0.5f;
            }
        }
        if (hasBar)
        {
            const float barX = table_->bounds.x + table_->bounds.width + theme_.padding * 0.5f;
            const Rect bar(barX, table_->bounds.y + scroll->frozenHeight, barWidth,
                    scrolledHeight > theme_.scrollbarMinThumb ? scrolledHeight
                                                              : theme_.scrollbarMinThumb);
            const float requestedThumb = bar.height * scrolledHeight / scroll->contentHeight;
            const float thumbHeight = requestedThumb > theme_.scrollbarMinThumb
                                              ? requestedThumb
                                              : theme_.scrollbarMinThumb;
            const float travel = bar.height - thumbHeight;
            const float thumbY =
                    travel > 0.0f ? bar.y + travel * scroll->offsetY / maximumScroll : bar.y;
            const Rect thumb(bar.x, thumbY, bar.width, thumbHeight);
            const WidgetId scrollbarId = combineIds(table_->id, 0x545343524f4c4cull);
            const uint32_t left = buttonIndex(PointerButton::Left);
            const Rect barClip = intersect(bar, tableFrameClip());
            if (pointerPressedIn(barClip, left) && activeWidget_ == InvalidWidgetId)
                activeWidget_ = scrollbarId;
            if (activeWidget_ == scrollbarId)
            {
                if (pointer_.down[left] && travel > 0.0f)
                {
                    const float normalized =
                            clamp((pointer_.position.y - bar.y - thumb.height * 0.5f) / travel,
                                    0.0f, 1.0f);
                    scroll->offsetY = normalized * maximumScroll;
                }
                if (pointer_.released[left]) activeWidget_ = InvalidWidgetId;
            }
            DrawList* drawList = currentDrawList();
            if (drawList)
            {
                paintScrollbar(*drawList, bar, thumb, theme_.inputBg, barClip, scrollbarId);
            }
        }
        const Rect region(table_->bounds.x, table_->bounds.y,
                table_->bounds.width + (hasBar ? barWidth + theme_.padding * 0.5f : 0.0f),
                style.height);
        const bool wheelMine = ownWheelArea(combineIds(table_->id, 0x54574845454cull),
                table_->nested ? intersect(region, tableFrameClip()) : region,
                static_cast<uint32_t>(childStack_.size()), maximumScroll > 0.0f);
        if (maximumScroll > 0.0f && wheelMine && pointer_.wheelY != 0.0f &&
                pointerOver(intersect(region, contentClip())))
        {
            scroll->offsetY -= pointer_.wheelY * scaledWidgetHeight();
            if (scroll->offsetY < 0.0f) scroll->offsetY = 0.0f;
            if (scroll->offsetY > maximumScroll) scroll->offsetY = maximumScroll;
            pointer_.wheelY = 0.0f;
        }
        table_->offsetY = scroll->offsetY;
        if (table_->freezeRows == 0) table_->rowY = table_->bounds.y - table_->offsetY;
    }

    scroll->offsetX = clamp(scroll->offsetX, 0.0f, tableMaximumOffsetX());
    if (table_->scrollX && tableMaximumOffsetX() > 0.0f)
    {
        const bool hidden = style.hideScrollbar;
        const float barHeight = hidden ? 0.0f : theme_.scrollbarWidth * 0.65f;
        const float barY = table_->viewHeight > 0.0f
                                   ? table_->bounds.y + table_->viewHeight - barHeight
                                   : table_->bounds.y + scroll->rowsHeight;
        table_->barStripH = barHeight;
        const Rect bar(table_->bounds.x, barY, table_->bounds.width, barHeight);
        const float maximum = tableMaximumOffsetX();
        const float visibleWidth = table_->bounds.width - table_->pinWidth;
        const float requestedThumb = visibleWidth * (visibleWidth / table_->contentWidth);
        const float thumbWidth = requestedThumb > theme_.scrollbarMinThumb
                                         ? requestedThumb
                                         : theme_.scrollbarMinThumb;
        const float travel = bar.width - table_->pinWidth - thumbWidth;
        const float thumbX = bar.x + table_->pinWidth +
                             (travel > 0.0f ? travel * (scroll->offsetX / maximum) : 0.0f);
        const Rect thumb(thumbX, bar.y, thumbWidth, bar.height);
        const WidgetId scrollbarId = combineIds(table_->id, 0x545343524f4c4c58ull);
        const uint32_t left = buttonIndex(PointerButton::Left);
        const Rect barClip = intersect(bar, tableFrameClip());
        if (!hidden && pointerPressedIn(barClip, left) && activeWidget_ == InvalidWidgetId)
            activeWidget_ = scrollbarId;
        if (activeWidget_ == scrollbarId)
        {
            if (pointer_.down[left] && travel > 0.0f)
            {
                const float normalized =
                        clamp((pointer_.position.x - bar.x - table_->pinWidth - thumb.width * 0.5f) /
                                        travel,
                                0.0f, 1.0f);
                scroll->offsetX = normalized * maximum;
            }
            if (pointer_.released[left]) activeWidget_ = InvalidWidgetId;
        }
        DrawList* drawList = currentDrawList();
        if (drawList && !hidden)
            paintScrollbar(*drawList, bar, thumb, theme_.inputBg, barClip, scrollbarId);
        const Rect xRegion(table_->bounds.x, table_->bounds.y, table_->bounds.width,
                table_->viewHeight > 0.0f ? table_->viewHeight : scroll->rowsHeight);
        const Rect xVisible =
                table_->nested ? intersect(xRegion, tableFrameClip()) : xRegion;
        // A table inside a cell goes first: the ones around it run before it, so they are
        // told for the next frame.
        const bool xHovered = xRegion.height > 0.0f && pointerOver(xVisible);
        if (xHovered)
        {
            for (int i = 0; i < tableDepth_; ++i)
                if (TableScrollState* around = tableScrolls_.find(tables_[i].id))
                    around->innerWheelFrame = frameNumber_;
            // Another table may have been added to the map above.
            scroll = tableScrolls_.find(table_->id);
        }
        const bool innerWheel =
                scroll->innerWheelFrame != 0u && scroll->innerWheelFrame + 1u >= frameNumber_;
        if (pointer_.wheelX != 0.0f && xHovered && !innerWheel)
        {
            scroll->offsetX -= pointer_.wheelX * scaledWidgetHeight();
            if (scroll->offsetX < 0.0f) scroll->offsetX = 0.0f;
            if (scroll->offsetX > maximum) scroll->offsetX = maximum;
            pointer_.wheelX = 0.0f;
        }
    }
    table_->offsetX = scroll->offsetX;
}

Rect Context::tableRowClip() const
{
    const Rect screen = popupClipRect();
    const float top = table_->row < table_->freezeRows ? table_->bounds.y
                                                     : table_->bounds.y + table_->frozenHeight;
    const float bottom = table_->scrollY ? table_->bounds.y + table_->viewHeight - table_->barStripH
                                        : screen.y + screen.height;
    float left = table_->bounds.x;
    float right = table_->bounds.x + table_->bounds.width + table_->barStrip;
    if (table_->scrollX && table_->freezeCols > 0 && table_->column >= 0 &&
            (tableColumnFlags(tableModelColumn(table_->column)) & TableColumnFlags::NoClip) == 0u)
    {
        if (table_->column < table_->freezeCols) right = table_->bounds.x + table_->pinWidth;
        else
            left = table_->bounds.x + table_->pinWidth;
    }
    return Rect(left, top, right > left ? right - left : 0.0f, bottom > top ? bottom - top : 0.0f);
}

void Context::loadTableOrder(const TableStyle& style)
{
    tableOrder_ = nullptr;
    if (!style.reorderable || table_->columns > TableOrderState::kMaxColumns) return;
    tableOrder_ = tableOrders_.find(table_->id);
    if (!tableOrder_ || tableOrder_->count != table_->columns)
    {
        tableOrders_.put(table_->id, TableOrderState());
        tableOrder_ = tableOrders_.find(table_->id);
        if (!tableOrder_) return;
        tableOrder_->count = table_->columns;
        for (int column = 0; column < table_->columns; ++column) tableOrder_->order[column] = column;
    }
    if (tableOrder_->reordering && tableOrder_->reorderFrame + 1u < frameNumber_)
    {
        if (activeWidget_ == tableOrder_->reorderWidget) activeWidget_ = InvalidWidgetId;
        tableOrder_->reordering = false;
        tableOrder_->reorderFrom = -1;
        tableOrder_->reorderTo = -1;
    }
}

int Context::tableModelColumn(int display) const
{
    if (!tableOrder_ || tableOrder_->count <= 0 || display < 0 || display >= tableOrder_->count)
        return display;
    return tableOrder_->order[display];
}

int Context::tableColumnIndex() const
{
    return tableModelColumn(table_->column);
}

int Context::tableColumnAtX(float x) const
{
    if (x < table_->bounds.x) return -1;
    for (int display = 0; display < table_->columns; ++display)
    {
        const float columnX = tableColumnX(display);
        if (x < columnX + tableColumnWidth(display)) return display;
    }
    return -1;
}

float Context::tableMaximumOffsetX() const
{
    if (!table_->scrollX) return 0.0f;
    const float visible = table_->bounds.width;
    return table_->contentWidth > visible ? table_->contentWidth - visible : 0.0f;
}

float Context::tableNaturalColumnX(int column) const
{
    float x = table_->bounds.x;
    for (int index = 0; index < column; ++index) x += tableColumnWidth(index);
    return x;
}

float Context::tableColumnX(int column) const
{
    const float natural = tableNaturalColumnX(column);
    if (!table_->scrollX || column < table_->freezeCols) return natural;
    return natural - table_->offsetX;
}

float Context::tableColumnWidth(int display) const
{
    if (display < 0 || display >= table_->columns || table_->columns <= 0) return 0.0f;
    // A largura é a da coluna do modelo, que anda com os dados quando a ordem muda.
    const int column = tableModelColumn(display);
    if (!table_->columnVisible.empty() &&
            static_cast<ct::Vector<uint8_t>::size_type>(column) < table_->columnVisible.size() &&
            table_->columnVisible[static_cast<ct::Vector<uint8_t>::size_type>(column)] == 0u)
        return 0.0f;
    const float declared = tableDeclaredWidth(column);
    if ((table_->style.sizingFixedFit || declared > 0.0f) &&
            static_cast<ct::Vector<float>::size_type>(column) < table_->userWidths.size() &&
            table_->userWidths[static_cast<ct::Vector<float>::size_type>(column)] > 0.0f)
        return table_->userWidths[static_cast<ct::Vector<float>::size_type>(column)];
    if (declared > 0.0f) return declared;
    if (table_->style.sizingFixedFit &&
            static_cast<ct::Vector<float>::size_type>(column) < table_->contentWidths.size() &&
            table_->contentWidths[static_cast<ct::Vector<float>::size_type>(column)] > 0.0f)
        return table_->contentWidths[static_cast<ct::Vector<float>::size_type>(column)];
    if (!table_->fixedWidths.empty())
    {
        float width = 0.0f;
        if (display + 1 == table_->columns)
            width = table_->bounds.x + table_->contentWidth - tableNaturalColumnX(display);
        else if (table_->stretchWeight > 0.0f)
        {
            const float weight =
                    table_->columnWeights.empty()
                            ? 1.0f
                            : table_->columnWeights[static_cast<ct::Vector<float>::size_type>(column)];
            width = larger(table_->contentWidth - table_->fixedSum, 0.0f) * weight /
                    table_->stretchWeight;
        }
        return larger(width, scaledWidgetHeight());
    }
    if (table_->columnWeights.empty() || table_->totalColumnWeight <= 0.0f)
        return table_->contentWidth / static_cast<float>(table_->columns);
    if (display + 1 == table_->columns)
        return table_->bounds.x + table_->contentWidth - tableNaturalColumnX(display);
    return table_->contentWidth *
           table_->columnWeights[static_cast<ct::Vector<float>::size_type>(column)] /
           table_->totalColumnWeight;
}

float Context::tableDeclaredWidth(int model) const
{
    if (model < 0 || static_cast<ct::Vector<float>::size_type>(model) >= table_->fixedWidths.size())
        return 0.0f;
    return table_->fixedWidths[static_cast<ct::Vector<float>::size_type>(model)];
}

void Context::measureFixedColumns()
{
    table_->fixedSum = 0.0f;
    table_->stretchWeight = 0.0f;
    table_->stretchCount = 0;
    if (table_->fixedWidths.empty()) return;
    for (int column = 0; column < table_->columns; ++column)
    {
        const ct::Vector<float>::size_type at = static_cast<ct::Vector<float>::size_type>(column);
        if (static_cast<ct::Vector<uint8_t>::size_type>(column) < table_->columnVisible.size() &&
                table_->columnVisible[static_cast<ct::Vector<uint8_t>::size_type>(column)] == 0u)
            continue;
        const float declared = tableDeclaredWidth(column);
        if (declared > 0.0f)
        {
            const bool dragged = at < table_->userWidths.size() && table_->userWidths[at] > 0.0f;
            table_->fixedSum += dragged ? table_->userWidths[at] : declared;
            continue;
        }
        table_->stretchWeight += at < table_->columnWeights.size() ? table_->columnWeights[at] : 1.0f;
        ++table_->stretchCount;
    }
}

bool Context::tableNextColumn()
{
    if (!tableActive_) return false;
    if (table_->column >= 0 && layout_.hasLastItem)
    {
        const float itemHeight = layout_.lastItem.y + layout_.lastItem.height - table_->rowY;
        if (itemHeight > table_->rowHeight) table_->rowHeight = itemHeight;
        measureTableCellWidth();
    }
    if (table_->cellShown &&
            (tableColumnFlags(tableModelColumn(table_->column)) & TableColumnFlags::IndentEnable) != 0u)
        table_->indent = layout_.origin.x - layout_.baseOriginX;
    table_->cellShown = false;
    if (table_->column + 1 >= table_->columns)
    {
        const float minimum = tableMinimumRowHeight();
        const float rowHeight = table_->rowHeight > minimum ? table_->rowHeight : minimum;
        const float step = rowHeight + tableRowSpacing();
        drawTableRowRest(rowHeight);
        if (table_->row < table_->freezeRows) table_->frozenHeight += step;
        table_->contentY += step;
        const bool nextFrozen = table_->row + 1 < table_->freezeRows;
        table_->rowY = table_->bounds.y + table_->contentY - (nextFrozen ? 0.0f : table_->offsetY);
        table_->column = 0;
        table_->rowHeight = 0.0f;
    }
    else
    {
        ++table_->column;
    }
    if (table_->column == 0)
    {
        ++table_->row;
        drawTableRowStyle();
    }
    const int model = tableModelColumn(table_->column);
    if (!table_->columnVisible.empty() &&
            static_cast<ct::Vector<uint8_t>::size_type>(model) < table_->columnVisible.size() &&
            table_->columnVisible[static_cast<ct::Vector<uint8_t>::size_type>(model)] == 0u)
        return false;
    const float cellX = tableColumnX(table_->column);
    const float indent = (tableColumnFlags(model) & TableColumnFlags::IndentEnable) != 0u
                                 ? table_->indent
                                 : 0.0f;
    table_->cellShown = true;
    layout_.origin.x = cellX + indent;
    layout_.baseOriginX = cellX;
    layout_.cursor = Vec2(cellX + indent, table_->rowY);
    layout_.lastItem = Rect();
    layout_.hasLastItem = false;
    layout_.hasExtent = false;
    layout_.fitRight = cellX;
    return true;
}

void Context::measureTableCellWidth()
{
    if (!table_->style.sizingFixedFit || table_->column < 0 || table_->column >= table_->columns)
        return;
    if (!layout_.hasExtent) return;
    const float content = layout_.fitRight - layout_.baseOriginX;
    if (content <= 0.0f) return;
    const float width = content + tablePadding(theme_.windowPadding * 2.0f);
    const int model = tableModelColumn(table_->column);
    if (model < 0 ||
            static_cast<ct::Vector<float>::size_type>(model) >= table_->contentWidths.size())
        return;
    if (width > table_->contentWidths[static_cast<ct::Vector<float>::size_type>(model)])
        table_->contentWidths[static_cast<ct::Vector<float>::size_type>(model)] = width;
}

float Context::tableMinimumRowHeight() const
{
    return table_->style.rowHeight > 0.0f ? table_->style.rowHeight : scaledWidgetHeight();
}

float Context::tableRowSpacing() const
{
    return table_->style.rowSpacing >= 0.0f ? table_->style.rowSpacing : theme_.itemSpacing;
}

// Where the background and the lines of the current row may be drawn.
Rect Context::tableRowStyleClip() const
{
    Rect clip = tableFrameClip();
    if (table_->scrollY || table_->scrollX || table_->overflows)
    {
        const Rect rows = tableRowClip();
        clip = intersect(clip,
                Rect(table_->bounds.x, rows.y, table_->bounds.width + table_->barStrip, rows.height));
    }
    return clip;
}

void Context::drawTableRowStyle()
{
    if (!table_->style.alternateRows && !table_->style.borders) return;
    DrawList* drawList = currentDrawList();
    if (!drawList) return;
    const Rect clip = tableRowStyleClip();
    const float top = table_->rowY - tableRowSpacing() * 0.5f;
    const float height = tableMinimumRowHeight() + tableRowSpacing();
    float band = height;
    if (table_->style.alternateRows && (table_->row & 1) != 0)
    {
        const ct::Vector<float>* tall = tableRowHeights_.find(table_->id);
        const auto row = static_cast<ct::Vector<float>::size_type>(table_->row);
        if (tall && row < tall->size() && (*tall)[row] > 0.0f)
            band = (*tall)[row] + tableRowSpacing();
    }
    if (table_->style.alternateRows && (table_->row & 1) != 0)
        drawList->addRectFilled(Rect(table_->bounds.x, top, table_->bounds.width, band),
                Color(theme_.textColor.r, theme_.textColor.g, theme_.textColor.b, 14u), clip);
    if (!table_->style.borders) return;
    const float left = table_->bounds.x;
    const float right = table_->bounds.x + table_->bounds.width;
    drawList->addLine(Vec2(left, top), Vec2(right, top), theme_.borderColor, clip, 1.0f);
    drawTableColumnLines(top, top + height, clip);
}

void Context::drawTableColumnLines(float top, float bottom, const Rect& clip)
{
    DrawList* drawList = currentDrawList();
    if (!drawList) return;
    const float left = table_->bounds.x;
    const float right = table_->bounds.x + table_->bounds.width;
    const bool pinned = table_->scrollX && table_->freezeCols > 0;
    const float pinRight = table_->bounds.x + table_->pinWidth;
    const Rect frozenClip = intersect(clip,
            Rect(left, clip.y, pinRight > left ? pinRight - left : 0.0f, clip.height));
    const float scrolledWidth = right + table_->barStrip - pinRight;
    const Rect scrolledClip = intersect(clip,
            Rect(pinRight, clip.y, scrolledWidth > 0.0f ? scrolledWidth : 0.0f, clip.height));
    for (int column = 0; column <= table_->columns; ++column)
    {
        const float x = column == table_->columns ? right : tableColumnX(column);
        Rect lineClip = clip;
        if (pinned && column < table_->columns)
            lineClip = column < table_->freezeCols ? frozenClip : scrolledClip;
        drawList->addLine(Vec2(x, top), Vec2(x, bottom), theme_.borderColor, lineClip, 1.0f);
    }
}

// A row may end taller than the lines drawn when it started.
void Context::drawTableRowRest(float rowHeight)
{
    const float minimum = tableMinimumRowHeight();
    if (table_->style.alternateRows && (table_->row & 1) != 0 && table_->row < 100000)
    {
        const float tall = rowHeight > minimum ? rowHeight : 0.0f;
        const auto row = static_cast<ct::Vector<float>::size_type>(table_->row);
        ct::Vector<float>* kept = tableRowHeights_.find(table_->id);
        if (kept && row < kept->size())
            (*kept)[row] = tall;
        else if (tall > 0.0f)
        {
            ct::Vector<float>& heights = tableRowHeights_[table_->id];
            while (heights.size() <= row) heights.push_back(0.0f);
            heights[row] = tall;
        }
    }
    if (!table_->style.borders) return;
    if (rowHeight <= minimum) return;
    const float from = table_->rowY + minimum + tableRowSpacing() * 0.5f;
    drawTableColumnLines(from, from + rowHeight - minimum, tableRowStyleClip());
}

bool Context::tableHeader(StringView labelText, int& sortColumn, bool& sortAscending)
{
    return tableHeaderCell(labelText, &sortColumn, &sortAscending);
}

void Context::tableHeader(StringView labelText)
{
    tableHeaderCell(labelText, nullptr, nullptr);
}

bool Context::tableHeaderCell(StringView labelText, int* sortColumn, bool* sortAscending)
{
    if (!tableActive_ || table_->column < 0 || table_->column >= table_->columns) return false;
    DrawList* drawList = currentDrawList();
    if (!drawList) return false;

    const StringView text = visibleLabel(labelText);
    if (table_->style.sizingFixedFit)
    {
        const TextMetrics headerMetrics = measureText(theme_.font, text, scaledFontSize());
        const int model = tableModelColumn(table_->column);
        const float fitted = headerMetrics.width + tablePadding(theme_.windowPadding * 2.0f);
        if (model >= 0 &&
                static_cast<ct::Vector<float>::size_type>(model) < table_->contentWidths.size() &&
                fitted > table_->contentWidths[static_cast<ct::Vector<float>::size_type>(model)])
            table_->contentWidths[static_cast<ct::Vector<float>::size_type>(model)] = fitted;
    }
    const float width = calcItemWidth();
    if (width <= 0.0f) return false;
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, width, tableMinimumRowHeight());
    const Rect clip = contentClip();
    const WidgetId columnId =
            combineIds(makeWidgetId(labelText), static_cast<uint64_t>(table_->column + 1));
    const WidgetId id = combineIds(columnId, 0x5441424c45484452ull);
    const uint32_t left = buttonIndex(PointerButton::Left);
    const unsigned flags = tableColumnFlags(tableModelColumn(table_->column));
    // The grip also takes width from the neighbour, unless the columns are sized on their own.
    const bool leftFixed = tableDeclaredWidth(tableModelColumn(table_->column)) > 0.0f;
    const unsigned gripFlags =
            table_->style.sizingFixedFit || leftFixed
                    ? flags
                    : flags | tableColumnFlags(tableModelColumn(table_->column + 1));
    const bool canResize = table_->resizableColumnWeights != nullptr &&
                           table_->column + 1 < table_->columns &&
                           (gripFlags & TableColumnFlags::NoResize) == 0u;
    const float gripWidth = 6.0f;
    const Rect resizeGrip(bounds.right() - gripWidth * 0.5f, bounds.y, gripWidth, bounds.height);
    const WidgetId resizeId = combineIds(id, 0x54424c5253495a45ull);
    if (debug_ && canResize) debugSubmit(resizeId, 8u);
    const bool pressedResize = canResize && pointerPressedIn(intersect(resizeGrip, clip), left) &&
                               activeWidget_ == InvalidWidgetId;
    if (pressedResize)
    {
        activeWidget_ = resizeId;
        focusedWidget_ = resizeId;
        tableResize_.tableId = table_->id;
        tableResize_.column = table_->column;
        tableResize_.lastPointerX = pointer_.position.x;
    }

    const bool resizing = activeWidget_ == resizeId && tableResize_.tableId == table_->id &&
                          tableResize_.column == table_->column;
    if (resizing && (pointer_.down[left] || pointer_.pressed[left] || pointer_.released[left]))
    {
        const float deltaX = pointer_.position.x - tableResize_.lastPointerX;
        const int leftModel = tableModelColumn(table_->column);
        const int rightModel = tableModelColumn(table_->column + 1);
        const float leftWidth = tableColumnWidth(table_->column);
        const float rightWidth = tableColumnWidth(table_->column + 1);
        const float pairWidth = leftWidth + rightWidth;
        const float minimumWidth = 32.0f;
        const bool rightFixed = tableDeclaredWidth(rightModel) > 0.0f;
        if (table_->style.sizingFixedFit || leftFixed)
        {
            const ct::Vector<float>::size_type model =
                    static_cast<ct::Vector<float>::size_type>(leftModel);
            if (deltaX != 0.0f && model < table_->userWidths.size())
            {
                table_->userWidths[model] =
                        leftWidth + deltaX > minimumWidth ? leftWidth + deltaX : minimumWidth;
                tableUserWidths_.put(table_->id, table_->userWidths);
                measureFixedColumns();
            }
        }
        else if (rightFixed)
        {
            // The stretch column on the left takes what the fixed one gives up.
            const ct::Vector<float>::size_type model =
                    static_cast<ct::Vector<float>::size_type>(rightModel);
            if (deltaX != 0.0f && pairWidth > minimumWidth * 2.0f &&
                    model < table_->userWidths.size())
            {
                table_->userWidths[model] =
                        clamp(rightWidth - deltaX, minimumWidth, pairWidth - minimumWidth);
                tableUserWidths_.put(table_->id, table_->userWidths);
                measureFixedColumns();
            }
        }
        else if (pairWidth > minimumWidth * 2.0f && deltaX != 0.0f)
        {
            const float nextLeftWidth =
                    clamp(leftWidth + deltaX, minimumWidth, pairWidth - minimumWidth);
            const float nextRightWidth = pairWidth - nextLeftWidth;
            // Among fixed columns only the stretch ones share a width.
            const float scale =
                    table_->fixedWidths.empty()
                            ? table_->totalColumnWeight / table_->contentWidth
                            : (table_->columnWeights[static_cast<ct::Vector<float>::size_type>(leftModel)] +
                                      table_->columnWeights[static_cast<ct::Vector<float>::size_type>(rightModel)]) /
                                      pairWidth;
            table_->columnWeights[static_cast<ct::Vector<float>::size_type>(leftModel)] =
                    nextLeftWidth * scale;
            table_->columnWeights[static_cast<ct::Vector<float>::size_type>(rightModel)] =
                    nextRightWidth * scale;
            table_->resizableColumnWeights[leftModel] =
                    table_->columnWeights[static_cast<ct::Vector<float>::size_type>(leftModel)];
            table_->resizableColumnWeights[rightModel] =
                    table_->columnWeights[static_cast<ct::Vector<float>::size_type>(rightModel)];
        }
        tableResize_.lastPointerX = pointer_.position.x;
    }
    if (resizing && pointer_.released[left])
    {
        activeWidget_ = InvalidWidgetId;
        tableResize_ = TableResizeState();
    }

    if (tableOrder_ && tableOrder_->count > 0 && !resizing)
    {
        const WidgetId reorderId = combineIds(id, 0x54424c524f524445ull);
        if (tableOrder_->reorderFrom < 0 && (flags & TableColumnFlags::NoReorder) == 0u &&
                pointerPressedIn(intersect(bounds, clip), left) &&
                activeWidget_ == InvalidWidgetId)
        {
            tableOrder_->reorderFrom = table_->column;
            tableOrder_->reorderTo = table_->column;
            tableOrder_->reorderStartX = pointer_.position.x;
            tableOrder_->reorderFrame = frameNumber_;
        }
        if (tableOrder_->reorderFrom == table_->column && !tableOrder_->reordering)
        {
            const float moved = pointer_.position.x - tableOrder_->reorderStartX;
            // O press perdeu-se quando a tabela não foi submetida no frame do largar.
            const bool stale = !pointer_.down[left] && !pointer_.released[left] &&
                               tableOrder_->reorderFrame + 1u < frameNumber_;
            const float threshold = dragThreshold_ * 1.25f;
            if ((pointer_.down[left] || pointer_.released[left]) &&
                    (moved > threshold || moved < -threshold))
            {
                tableOrder_->reordering = true;
                tableOrder_->reorderFrame = frameNumber_;
                tableOrder_->reorderWidget = reorderId;
                activeWidget_ = reorderId;
                focusedWidget_ = reorderId;
            }
            else if (pointer_.released[left] || stale)
                tableOrder_->reorderFrom = -1;
        }
        if (tableOrder_->reordering && activeWidget_ == reorderId)
        {
            tableOrder_->reorderFrame = frameNumber_;
            tableOrder_->reorderTo = tableColumnAtX(pointer_.position.x);
            // Nothing crosses a NoReorder column.
            const int from = tableOrder_->reorderFrom;
            const int to = tableOrder_->reorderTo;
            for (int d = from < to ? from : to; to >= 0 && d <= (from < to ? to : from); ++d)
            {
                if ((tableColumnFlags(tableModelColumn(d)) & TableColumnFlags::NoReorder) == 0u)
                    continue;
                tableOrder_->reorderTo = -1;
                break;
            }
            if (pointer_.released[left])
            {
                if (tableOrder_->reorderTo >= 0 &&
                        tableOrder_->reorderTo != tableOrder_->reorderFrom)
                {
                    tableOrder_->dropFrom = tableOrder_->reorderFrom;
                    tableOrder_->dropTo = tableOrder_->reorderTo;
                }
                tableOrder_->reordering = false;
                tableOrder_->reorderFrom = -1;
                tableOrder_->reorderTo = -1;
                activeWidget_ = InvalidWidgetId;
            }
        }
        if (tableOrder_->reordering && tableOrder_->reorderTo == table_->column)
            drawList->addRect(bounds, theme_.dialogBtnPrimary, clip, 2.0f);
    }

    const bool sortable = sortColumn != nullptr && sortAscending != nullptr &&
                          (flags & TableColumnFlags::NoSort) == 0u;
    const bool hovered = sortable && !resizing && itemHovered(bounds, clip, id);
    const bool clicked = sortable && !resizing && itemClicked(bounds, clip, id);
    if (!sortable)
    {
        const bool headerHovered = !resizing && itemHovered(bounds, clip, id);
        if (headerHovered) table_->headerHoveredColumn = table_->column;
    }
    else if (hovered)
        table_->headerHoveredColumn = table_->column;
    const int modelColumn = tableModelColumn(table_->column);
    bool changed = false;
    const bool preferDescending = (flags & TableColumnFlags::PreferSortDescending) != 0u;
    if (clicked)
    {
        if (*sortColumn == modelColumn) *sortAscending = !*sortAscending;
        else
        {
            *sortColumn = modelColumn;
            *sortAscending = !preferDescending;
        }
        changed = true;
    }
    else if (sortable && *sortColumn < 0 && (flags & TableColumnFlags::DefaultSort) != 0u)
    {
        *sortColumn = modelColumn;
        *sortAscending = !preferDescending;
        changed = true;
    }

    const bool sorted = sortable && *sortColumn == modelColumn;
    const Color background = sorted ? theme_.selectableSelected
                                    : (hovered ? theme_.buttonHovered : theme_.panelColor);
    drawList->addRectFilled(bounds, background, clip);
    drawList->addRect(bounds, theme_.borderColor, clip);
    if (canResize)
    {
        const bool resizeHovered =
                resizing || contains(intersect(resizeGrip, clip), pointer_.position);
        const Color gripColor = resizeHovered ? theme_.dialogBtnPrimary : theme_.borderColor;
        drawList->addLine(Vec2(bounds.right(), bounds.y + 2.0f),
                Vec2(bounds.right(), bounds.bottom() - 2.0f), gripColor, clip,
                resizeHovered ? 2.0f : 1.0f);
    }

    const float padding = tablePadding(theme_.windowPadding * 0.5f);
    const float arrowSize = bounds.height * 0.28f;
    const float arrowReserve = sorted ? arrowSize + padding : 0.0f;
    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    drawText(*drawList, theme_.font, text,
            Vec2(bounds.x + padding, bounds.y + (bounds.height - metrics.height) * 0.5f),
            scaledFontSize(), theme_.labelText, clip);
    if (sorted && bounds.width > padding * 2.0f + arrowReserve)
    {
        const float centerX = bounds.x + bounds.width - padding - arrowSize * 0.5f;
        const float centerY = bounds.y + bounds.height * 0.5f;
        const bool ascending = *sortAscending;
        const Vec2 arrow[] = {
            ascending ? Vec2(centerX - arrowSize * 0.5f, centerY + arrowSize * 0.35f)
                      : Vec2(centerX - arrowSize * 0.5f, centerY - arrowSize * 0.35f),
            ascending ? Vec2(centerX + arrowSize * 0.5f, centerY + arrowSize * 0.35f)
                      : Vec2(centerX + arrowSize * 0.5f, centerY - arrowSize * 0.35f),
            ascending ? Vec2(centerX, centerY - arrowSize * 0.5f)
                      : Vec2(centerX, centerY + arrowSize * 0.5f)
        };
        drawList->addPolygonFilled(Span<const Vec2>(arrow), theme_.labelText, clip);
    }
    advanceLayout(bounds);
    if (changed) item_.edited = true;
    return changed;
}

// Moves to the first cell of a new row, for the calls that draw a whole row themselves.
bool Context::tableRowStart()
{
    if (!tableActive_ || table_->columns <= 0) return false;
    while (table_->column >= 0 && table_->column + 1 < table_->columns) tableNextColumn();
    tableNextColumn();
    return currentDrawList() != nullptr;
}

void Context::tableRowEnd(float height)
{
    table_->column = table_->columns - 1;
    table_->cellShown = false;
    table_->rowHeight = height;
    layout_.lastItem = Rect();
    layout_.hasLastItem = false;
    layout_.hasExtent = false;
}

void Context::tableGroupHeadersRow(Span<const TableColumnGroup> groups)
{
    if (!tableRowStart()) return;
    DrawList* drawList = currentDrawList();
    const float height = tableMinimumRowHeight();
    const float rowY = table_->rowY;
    const bool pinned = table_->scrollX && table_->freezeCols > 0;
    const float padding = tablePadding(theme_.windowPadding * 0.5f);
    const auto groupOf = [&](int display) -> int {
        const int model = tableModelColumn(display);
        for (Span<const TableColumnGroup>::size_type g = 0u; g < groups.size(); ++g)
            if (model >= groups[g].first && model - groups[g].first < groups[g].count)
                return static_cast<int>(g);
        return -1;
    };
    int display = 0;
    while (display < table_->columns)
    {
        const float width = tableColumnWidth(display);
        if (width <= 0.0f)
        {
            ++display;
            continue;
        }
        const int group = groupOf(display);
        const float left = tableColumnX(display);
        float right = left + width;
        int next = display + 1;
        for (; group >= 0 && next < table_->columns; ++next)
        {
            const float nextWidth = tableColumnWidth(next);
            if (nextWidth <= 0.0f) continue;
            if (groupOf(next) != group ||
                    (pinned && (next < table_->freezeCols) != (display < table_->freezeCols)))
                break;
            right = tableColumnX(next) + nextWidth;
        }
        // The clip of the run is that of its first column: frozen or scrolled.
        table_->column = display;
        const Rect cell(left, rowY, right - left, height);
        const Rect clip = contentClip();
        const Rect visible = intersect(cell, clip);
        if (visible.width > 0.0f && visible.height > 0.0f)
        {
            const WidgetId id = combineIds(table_->id,
                    0x5441424c47525000ull + static_cast<uint64_t>(display));
            if (itemHovered(cell, clip, id))
                table_->headerHoveredColumn = tableColumnAtX(pointer_.position.x);
            drawList->addRectFilled(cell, theme_.panelColor, clip);
            drawList->addRect(cell, theme_.borderColor, clip);
            if (group >= 0)
            {
                const StringView text =
                        visibleLabel(groups[static_cast<Span<const TableColumnGroup>::size_type>(group)].label);
                const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
                // It stays in sight while the start of a scrolled run is outside.
                drawText(*drawList, theme_.font, text,
                        Vec2(visible.x + padding, cell.y + (height - metrics.height) * 0.5f),
                        scaledFontSize(), theme_.labelText, visible);
            }
        }
        display = next;
    }
    tableRowEnd(height);
}

void Context::tableAngledHeadersRow(Span<const StringView> labels, float angle)
{
    if (!tableRowStart()) return;
    DrawList* drawList = currentDrawList();
    if (!(angle >= -50.0f && angle <= 50.0f))
        angle = angle > 50.0f ? 50.0f : (angle < -50.0f ? -50.0f : 35.0f);
    const float radians = angle * 3.14159265358979323846f / 180.0f;
    const float sine = sinf(radians), cosine = cosf(radians), slope = sine / cosine;
    const float padding = theme_.windowPadding * 0.5f;
    const bool turned = textProvider_ &&
                        textProvider_->appendTextRotated(*drawList, theme_.font, StringView(),
                                Vec2(), Vec2(1.0f, 0.0f), scaledFontSize(), theme_.labelText, Rect());
    const float line = measureText(theme_.font, StringView("Ag"), scaledFontSize()).height;
    float tallest = 0.0f;
    for (Span<const StringView>::size_type i = 0u; i < labels.size(); ++i)
    {
        const StringView text = visibleLabel(labels[i]);
        float tall = 0.0f;
        if (turned)
            tall = measureText(theme_.font, text, scaledFontSize()).width * cosine +
                   line * fabsf(sine);
        // Without rotation the upright letters stand one below the other, along the slant.
        else
            for (StringView::size_type at = 0u; at < text.size(); ++at)
                if ((static_cast<uint8_t>(text[at]) & 0xC0u) != 0x80u) tall += line;
        tallest = larger(tallest, tall);
    }
    const float height = larger(ceilf(tallest + padding * 2.0f), tableMinimumRowHeight());
    const float rowY = table_->rowY;
    const float bottom = rowY + height;
    const float lean = height * slope;
    const bool pinned = table_->scrollX && table_->freezeCols > 0;
    const float tableRight = table_->bounds.x + table_->bounds.width;
    const float pinRight = table_->bounds.x + table_->pinWidth;
    // The frozen columns go last, over what leans towards them.
    for (int pass = 0; pass < 2; ++pass)
    {
        for (int display = 0; display < table_->columns; ++display)
        {
            const bool frozen = pinned && display < table_->freezeCols;
            if (frozen != (pass == 1)) continue;
            const float width = tableColumnWidth(display);
            if (width <= 0.0f) continue;
            table_->column = display;
            const float x = tableColumnX(display);
            Rect clip = tableFrameClip();
            if (table_->scrollY || table_->scrollX || table_->overflows)
            {
                const Rect rows = tableRowClip();
                // The last columns may lean past the table when nothing scrolls sideways.
                float from = table_->bounds.x + (lean < 0.0f ? lean : 0.0f);
                float to = tableRight + table_->barStrip + (lean > 0.0f && !table_->scrollX ? lean : 0.0f);
                if (pinned && frozen) to = pinRight + (lean > 0.0f ? lean : 0.0f);
                else if (pinned) from = pinRight;
                clip = intersect(clip, Rect(from, rows.y, to > from ? to - from : 0.0f, rows.height));
            }
            const Vec2 corners[] = { Vec2(x, bottom), Vec2(x + lean, rowY),
                Vec2(x + width + lean, rowY), Vec2(x + width, bottom) };
            drawList->addPolygonFilled(Span<const Vec2>(corners), theme_.panelColor, clip);
            drawList->addLine(corners[0], corners[1], theme_.borderColor, clip, 1.0f);
            drawList->addLine(corners[2], corners[3], theme_.borderColor, clip, 1.0f);
            drawList->addLine(corners[0], corners[3], theme_.borderColor, clip, 1.0f);
            // The pointer is over a header when it is inside the slanted cell.
            const Vec2 at = pointer_.position;
            const float upright = at.x - (bottom - at.y) * slope;
            if (at.y >= rowY && at.y < bottom && upright >= x && upright < x + width &&
                    pointerOver(clip))
                table_->headerHoveredColumn = display;
            const int model = tableModelColumn(display);
            if (model < 0 || static_cast<Span<const StringView>::size_type>(model) >= labels.size())
                continue;
            const StringView text =
                    visibleLabel(labels[static_cast<Span<const StringView>::size_type>(model)]);
            if (text.empty()) continue;
            if (turned)
            {
                const float middle = bottom - padding - line * 0.5f * fabsf(sine);
                const Vec2 centre(x + width * 0.5f + (bottom - middle) * slope, middle);
                textProvider_->appendTextRotated(*drawList, theme_.font, text,
                        Vec2(centre.x - cosine * line * 0.5f, centre.y - sine * line * 0.5f),
                        Vec2(sine, -cosine), scaledFontSize(), theme_.labelText, clip);
                continue;
            }
            // First letter at the top, as it is read.
            int letters = 0;
            for (StringView::size_type c = 0u; c < text.size(); ++c)
                if ((static_cast<uint8_t>(text[c]) & 0xC0u) != 0x80u) ++letters;
            StringView::size_type begin = 0u;
            for (int letter = 0; letter < letters; ++letter)
            {
                StringView::size_type end = begin + 1u;
                while (end < text.size() && (static_cast<uint8_t>(text[end]) & 0xC0u) == 0x80u) ++end;
                const StringView one(text.data() + begin, end - begin);
                const float y = bottom - padding - static_cast<float>(letters - letter) * line;
                const float centre = x + width * 0.5f + (bottom - y - line * 0.5f) * slope;
                const float wide = measureText(theme_.font, one, scaledFontSize()).width;
                drawText(*drawList, theme_.font, one, Vec2(centre - wide * 0.5f, y),
                        scaledFontSize(), theme_.labelText, clip);
                begin = end;
            }
        }
    }
    tableRowEnd(height);
}

bool Context::tableTreeCell(StringView labelText, int depth, bool hasChildren, bool& expanded)
{
    if (!tableActive_ || table_->column < 0 || table_->column >= table_->columns) return false;
    DrawList* drawList = currentDrawList();
    if (!drawList) return false;
    const float width = availableWidth();
    if (width <= 0.0f) return false;

    const float height = tableMinimumRowHeight();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, width, height);
    const Rect clip = intersect(contentClip(), bounds);
    const float step = height * 0.7f > 10.0f ? height * 0.7f : 10.0f;
    const int level = depth > 0 ? depth : 0;
    const float centerY = bounds.y + height * 0.5f;
    const float bandTop = bounds.y - tableRowSpacing() * 0.5f;
    const float bandBottom = bounds.y + height + tableRowSpacing() * 0.5f;
    const Color guide(theme_.textColor.r, theme_.textColor.g, theme_.textColor.b, 60u);

    for (int l = 0; l < level; ++l)
    {
        const float x = bounds.x + (static_cast<float>(l) + 0.5f) * step;
        drawList->addLine(Vec2(x, bandTop), Vec2(x, bandBottom), guide, clip, 1.0f);
    }

    const float nodeX = bounds.x + static_cast<float>(level) * step;
    bool toggled = false;
    if (hasChildren)
    {
        const Rect arrowRect(nodeX, bounds.y, step, height);
        const WidgetId rowId =
                combineIds(table_->id, 0x5452454543454c4cull + static_cast<uint64_t>(table_->row));
        const WidgetId id =
                combineIds(rowId, static_cast<uint64_t>(tableModelColumn(table_->column)) + 1u);
        const bool hovered = itemHovered(arrowRect, contentClip(), id);
        if (itemClicked(arrowRect, contentClip(), id))
        {
            expanded = !expanded;
            toggled = true;
            item_.toggledOpen = true;
        }
        const float size = height * 0.28f;
        const float cx = nodeX + step * 0.5f;
        const Vec2 arrow[] = { expanded ? Vec2(cx - size, centerY - size * 0.5f)
                                        : Vec2(cx - size * 0.5f, centerY - size),
            expanded ? Vec2(cx + size, centerY - size * 0.5f)
                     : Vec2(cx - size * 0.5f, centerY + size),
            expanded ? Vec2(cx, centerY + size * 0.6f) : Vec2(cx + size * 0.7f, centerY) };
        drawList->addPolygonFilled(Span<const Vec2>(arrow),
                hovered ? theme_.textColor : theme_.menuSubmenuArrow, clip);
    }
    else if (level > 0)
    {
        drawList->addLine(Vec2(bounds.x + (static_cast<float>(level) - 0.5f) * step, centerY),
                Vec2(nodeX + step * 0.5f, centerY), guide, clip, 1.0f);
    }

    const float padding = tablePadding(theme_.windowPadding * 0.25f);
    const StringView text = visibleLabel(labelText);
    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    drawText(*drawList, theme_.font, text,
            Vec2(nodeX + step + padding, bounds.y + (height - metrics.height) * 0.5f),
            scaledFontSize(), theme_.labelText, clip);
    advanceLayout(bounds);
    return toggled;
}

void Context::endTable()
{
    if (scopes_ && !closeScope(ScopeTable)) return;
    if (!tableActive_) return;
    if (tableOrder_ && tableOrder_->dropFrom >= 0 && tableOrder_->dropTo >= 0)
    {
        const int from = tableOrder_->dropFrom;
        const int to = tableOrder_->dropTo;
        const int moved = tableOrder_->order[from];
        if (from < to)
            for (int i = from; i < to; ++i) tableOrder_->order[i] = tableOrder_->order[i + 1];
        else
            for (int i = from; i > to; --i) tableOrder_->order[i] = tableOrder_->order[i - 1];
        tableOrder_->order[to] = moved;
        tableOrder_->dropFrom = -1;
        tableOrder_->dropTo = -1;
    }
    if (table_->column >= 0 && layout_.hasLastItem)
    {
        const float itemHeight = layout_.lastItem.y + layout_.lastItem.height - table_->rowY;
        if (itemHeight > table_->rowHeight) table_->rowHeight = itemHeight;
        measureTableCellWidth();
    }
    if (table_->style.sizingFixedFit && table_->id != InvalidWidgetId)
    {
        const ct::Vector<float>* stored = tableFitWidths_.find(table_->id);
        for (ct::Vector<float>::size_type i = 0u; i < table_->contentWidths.size(); ++i)
        {
            if (table_->contentWidths[i] > 0.0f) continue;
            if (stored && i < stored->size()) table_->contentWidths[i] = (*stored)[i];
        }
        tableFitWidths_.put(table_->id, table_->contentWidths);
    }
    float height = 0.0f;
    if (table_->column >= 0)
    {
        const float minimum = tableMinimumRowHeight();
        const float rowHeight = table_->rowHeight > minimum ? table_->rowHeight : minimum;
        if (table_->row < table_->freezeRows) table_->frozenHeight += rowHeight + tableRowSpacing();
        drawTableRowRest(rowHeight);
        const float rowsHeight = table_->contentY + rowHeight;
        if (TableScrollState* scroll = tableScrolls_.find(table_->id))
            scroll->rowsHeight = rowsHeight > 0.0f ? rowsHeight : 0.0f;
        if (table_->scrollY)
        {
            TableScrollState* scroll = tableScrolls_.find(table_->id);
            if (scroll)
            {
                const float contentHeight = table_->contentY + rowHeight - table_->frozenHeight;
                scroll->contentHeight = contentHeight > 0.0f ? contentHeight : 0.0f;
                scroll->frozenHeight = table_->frozenHeight;
            }
            height = table_->viewHeight;
        }
        else
        {
            height = table_->rowY + rowHeight - table_->bounds.y + table_->barStripH;
        }
        DrawList* drawList = table_->style.borders ? currentDrawList() : nullptr;
        if (drawList)
        {
            const float bottom = table_->scrollY
                                         ? table_->bounds.y + table_->viewHeight
                                         : table_->rowY + rowHeight + tableRowSpacing() * 0.5f;
            drawList->addLine(Vec2(table_->bounds.x, bottom),
                    Vec2(table_->bounds.x + table_->bounds.width, bottom), theme_.borderColor,
                    contentClip(), 1.0f);
        }
    }
    else if (table_->scrollY)
    {
        // No rows at all: the table keeps the height it asked for, and nothing is
        // left to scroll.
        if (TableScrollState* scroll = tableScrolls_.find(table_->id))
        {
            scroll->contentHeight = 0.0f;
            scroll->frozenHeight = 0.0f;
            scroll->rowsHeight = 0.0f;
            scroll->offsetY = 0.0f;
        }
        height = table_->viewHeight;
    }
    const LayoutState parent = table_->parentLayout;
    const Rect bounds(parent.cursor.x, parent.cursor.y, table_->bounds.width, height);
    const bool inCell = table_->nested;
    const bool fillsCell = table_->fillsCell;
    table_->reset();
    tableOrder_ = nullptr;
    tableActive_ = tableDepth_ > tableBase_;
    if (tableActive_)
    {
        table_ = &tables_[--tableDepth_];
        // The inner table may have moved the stored orders around.
        if (table_->style.reorderable && table_->columns <= TableOrderState::kMaxColumns)
            tableOrder_ = tableOrders_.find(table_->id);
    }
    if (!idStack_.empty()) idStack_.pop_back();
    layout_ = parent;
    if (height <= 0.0f) return;
    if (inCell)
    {
        if (pointerOver(intersect(bounds, contentClip()))) table_->innerHovered = true;
        // A table that took what was left of the cell does not widen a fit column.
        fillEdgeSet_ = fillsCell;
        fillEdge_ = bounds.x + bounds.width;
    }
    advanceLayout(bounds);
}

bool Context::beginColumns(StringView idText, int count, bool border, float width)
{
    if (count < 1) count = 1;
    if (count > 32) count = 32;
    if (!beginTable(idText, count, width)) return false;
    const ct::Vector<float>::size_type size = static_cast<ct::Vector<float>::size_type>(count);
    const ct::Vector<float>* shares = columnShares_.find(table_->id);
    if (!shares || shares->size() != size)
    {
        ct::Vector<float> even;
        even.assign(size, 1.0f / static_cast<float>(count));
        columnShares_.put(table_->id, even);
        shares = columnShares_.find(table_->id);
    }
    table_->columnWeights.clear();
    table_->totalColumnWeight = 0.0f;
    for (ct::Vector<float>::size_type i = 0u; shares && i < size; ++i)
    {
        table_->columnWeights.push_back((*shares)[i]);
        table_->totalColumnWeight += (*shares)[i];
    }
    TableStyle style;
    style.rowHeight = 1.0f;
    configureTable(style);
    ColumnsEntry entry;
    entry.table = table_->id;
    entry.border = border;
    columnsStack_.push_back(entry);
    nextColumn();
    return true;
}

bool Context::inColumns() const
{
    return tableActive_ && !columnsStack_.empty() && table_->id == columnsStack_.back().table;
}

// The tallest item counts, not only the last one.
void Context::measureColumnRow()
{
    if (table_->column < 0 || !layout_.hasExtent) return;
    const float height = layout_.contentExtent.y - table_->rowY;
    if (height > table_->rowHeight) table_->rowHeight = height;
}

void Context::nextColumn()
{
    if (!inColumns()) return;
    measureColumnRow();
    if (!tableNextColumn() || table_->column == 0) return;
    layout_.origin.x += theme_.itemSpacing;
    layout_.cursor.x += theme_.itemSpacing;
}

int Context::columnIndex() const
{
    return inColumns() && table_->column > 0 ? table_->column : 0;
}

int Context::columnCount() const
{
    return inColumns() ? table_->columns : 1;
}

float Context::columnWidth(int column) const
{
    if (!inColumns()) return 0.0f;
    return tableColumnWidth(column < 0 ? table_->column : column);
}

void Context::setColumnWidth(int column, float width)
{
    if (!inColumns() || column < 0 || column >= table_->columns || table_->columns < 2) return;
    ct::Vector<float>* shares = columnShares_.find(table_->id);
    if (!shares || !(width >= 0.0f) || !(table_->contentWidth > 0.0f)) return;
    const int beside = column + 1 < table_->columns ? column + 1 : column - 1;
    float& mine = (*shares)[static_cast<ct::Vector<float>::size_type>(column)];
    float& other = (*shares)[static_cast<ct::Vector<float>::size_type>(beside)];
    const float pair = mine + other;
    const float minimum = fminf(32.0f / table_->contentWidth, pair * 0.5f);
    mine = clamp(width / table_->contentWidth, minimum, pair - minimum);
    other = pair - mine;
}

void Context::dragColumnBorders()
{
    DrawList* drawList = currentDrawList();
    if (!drawList) return;
    const float top = table_->bounds.y;
    const float height = table_->rowY + table_->rowHeight - top;
    if (height <= 0.0f) return;
    const Rect clip = tableFrameClip();
    const uint32_t left = buttonIndex(PointerButton::Left);
    for (int i = 1; i < table_->columns; ++i)
    {
        const float x = tableColumnX(i);
        const Rect grip = intersect(Rect(x - 4.0f, top, 8.0f, height), clip);
        const WidgetId id = combineIds(table_->id, 0x434f4c5500ull + static_cast<uint64_t>(i));
        const bool usable = !isDisabled();
        if (usable && activeWidget_ == InvalidWidgetId && pointerPressedIn(grip, left))
        {
            activeWidget_ = id;
            columnGrab_ = pointer_.pressedPosition[left].x - x;
        }
        const bool dragged = activeWidget_ == id;
        const bool over = usable && activeWidget_ == InvalidWidgetId && pointerOver(grip);
        if (dragged)
        {
            const float wanted = pointer_.position.x - columnGrab_ - tableColumnX(i - 1);
            setColumnWidth(i - 1, larger(wanted, 0.0f));
            if (pointer_.released[left] || !pointer_.down[left]) activeWidget_ = InvalidWidgetId;
        }
        if (dragged || over) pointerCursor_ = PointerCursor::ResizeHorizontal;
        drawList->addRectFilled(Rect(floorf(x), top, 1.0f, height),
                dragged || over ? theme_.focusColor : theme_.borderColor, clip);
    }
}

void Context::endColumns()
{
    int depth = -1;
    while (!columnsStack_.empty() && depth < 0)
    {
        for (int i = tableDepth_; tableActive_ && depth < 0 && i >= tableBase_; --i)
            if (tables_[i].id == columnsStack_.back().table) depth = i;
        if (depth < 0) columnsStack_.pop_back();
    }
    if (depth < 0)
    {
        if (scopes_) noteError(DebugEvent::Unopened, "columns", "");
        return;
    }
    // Tables left open inside go first.
    for (int i = tableDepth_; i > depth; --i) endTable();
    if (!inColumns()) return;
    measureColumnRow();
    if (columnsStack_.back().border) dragColumnBorders();
    columnsStack_.pop_back();
    endTable();
}

bool Context::beginPropertyRow(StringView labelText, float labelWidth)
{
    if (!currentWindow() || propertyRowActive_ || tableActive_) return false;
    const float width = availableWidth();
    if (width <= 0.0f) return false;
    const float resolvedLabelWidth = labelWidth > 0.0f ? labelWidth : width * 0.38f;
    const float valueX = layout_.cursor.x + resolvedLabelWidth;
    if (valueX >= layout_.cursor.x + width) return false;
    propertyRow_.parentLayout = layout_;
    propertyRow_.bounds = Rect(layout_.cursor.x, layout_.cursor.y, width, scaledWidgetHeight());
    DrawList* drawList = currentDrawList();
    if (!drawList) return false;
    const StringView text = visibleLabel(labelText);
    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    drawText(*drawList, theme_.font, text,
            Vec2(propertyRow_.bounds.x,
                    propertyRow_.bounds.y + (propertyRow_.bounds.height - metrics.height) * 0.5f),
            scaledFontSize(), theme_.labelText, contentClip());
    const WidgetId parentId = idStack_.empty() ? InvalidWidgetId : idStack_.back();
    idStack_.push_back(
            combineIds(parentId, combineIds(makeWidgetId(labelText), 0x50524f50524f57ull)));
    layout_.origin.x = valueX;
    layout_.baseOriginX = valueX;
    layout_.cursor = Vec2(valueX, propertyRow_.bounds.y);
    layout_.lastItem = Rect();
    layout_.hasLastItem = false;
    layout_.hasExtent = false;
    propertyRowActive_ = true;
    if (scopes_) openScope(ScopePropertyRow, labelText);
    return true;
}

void Context::endPropertyRow()
{
    if (scopes_ && !closeScope(ScopePropertyRow)) return;
    if (!propertyRowActive_) return;
    float height = propertyRow_.bounds.height;
    if (layout_.hasLastItem)
    {
        const float itemHeight =
                layout_.lastItem.y + layout_.lastItem.height - propertyRow_.bounds.y;
        if (itemHeight > height) height = itemHeight;
    }
    const LayoutState parent = propertyRow_.parentLayout;
    const Rect bounds(parent.cursor.x, parent.cursor.y, propertyRow_.bounds.width, height);
    propertyRow_ = PropertyRowState();
    propertyRowActive_ = false;
    if (!idStack_.empty()) idStack_.pop_back();
    layout_ = parent;
    advanceLayout(bounds);
}

void Context::progressBar(float value, float maximum, float width, StringView overlay)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, scaledWidgetHeight());
    progressBar(value, maximum,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            overlay);
    advanceLayout(bounds);
}

namespace
{
// Altura de um plot sem altura explicita: oito linhas de texto, como o ImGui.
inline float defaultPlotHeight(float fontSize)
{
    return fontSize * 8.0f;
}
} // namespace

int Context::plotLines(StringView label, const float* values, int count, float width, float height,
        int offset, StringView overlay, float scaleMin, float scaleMax, int stride)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const float resolvedHeight = height > 0.0f ? height : defaultPlotHeight(scaledFontSize());
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, resolvedHeight);
    const int hovered = plotLines(label, values, count,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            offset, overlay, scaleMin, scaleMax, stride);
    advanceLayout(bounds);
    return hovered;
}

int Context::plotHistogram(StringView label, const float* values, int count, float width,
        float height, int offset, StringView overlay, float scaleMin, float scaleMax, int stride)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const float resolvedHeight = height > 0.0f ? height : defaultPlotHeight(scaledFontSize());
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, resolvedHeight);
    const int hovered = plotHistogram(label, values, count,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            offset, overlay, scaleMin, scaleMax, stride);
    advanceLayout(bounds);
    return hovered;
}

int Context::plotLines(StringView label, PlotGetter getter, void* user, int count, float width,
        float height, int offset, StringView overlay, float scaleMin, float scaleMax)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const float resolvedHeight = height > 0.0f ? height : defaultPlotHeight(scaledFontSize());
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, resolvedHeight);
    const int hovered = plotLines(label, getter, user, count,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            offset, overlay, scaleMin, scaleMax);
    advanceLayout(bounds);
    return hovered;
}

int Context::plotHistogram(StringView label, PlotGetter getter, void* user, int count, float width,
        float height, int offset, StringView overlay, float scaleMin, float scaleMax)
{
    const float resolvedWidth = width > 0.0f ? width : calcItemWidth();
    const float resolvedHeight = height > 0.0f ? height : defaultPlotHeight(scaledFontSize());
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, resolvedWidth, resolvedHeight);
    const int hovered = plotHistogram(label, getter, user, count,
            Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y, bounds.width,
                    bounds.height),
            offset, overlay, scaleMin, scaleMax);
    advanceLayout(bounds);
    return hovered;
}

void Context::label(StringView text)
{
    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    // O alinhamento com uma moldura desloca o texto, não o cursor: o item seguinte
    // da mesma linha (um botão, por exemplo) tem de ficar onde ficaria.
    const float frameOffset = textFrameOffset(metrics);
    label(text, Vec2(layout_.cursor.x - layout_.origin.x,
                        layout_.cursor.y + frameOffset - layout_.origin.y));
    advanceLayout(Rect(layout_.cursor.x, layout_.cursor.y, metrics.width, metrics.height));
}

void Context::textItem(StringView text, const Color& color, const Vec2& localPosition)
{
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    if (!window || !drawList) return;
    const Rect resolved = contentRect(Rect(localPosition.x, localPosition.y, 0.0f, 0.0f));
    drawText(*drawList, theme_.font, text, Vec2(resolved.x, resolved.y), scaledFontSize(), color,
            contentClip());
}

StringView::size_type Context::wrapLongWord(StringView text, StringView::size_type wordEnd,
        StringView::size_type from, float wrapWidth, ct::Vector<StringView>& lines) const
{
    // Cada pedaço acaba num limite de codepoint: os bytes de continuação de uma
    // sequência UTF-8 têm os dois bits de cima a 10, por isso saltam-se.
    StringView::size_type cut = from;
    float width = 0.0f;
    while (cut < wordEnd)
    {
        StringView::size_type next = cut + 1u;
        while (next < wordEnd && (static_cast<unsigned char>(text[next]) & 0xC0u) == 0x80u) ++next;
        const float piece =
                measureText(theme_.font, StringView(text.data() + cut, next - cut), scaledFontSize())
                        .width;
        if (cut > from && width + piece > wrapWidth) break;
        width += piece;
        cut = next;
    }
    lines.push_back(StringView(text.data() + from, cut - from));
    return cut;
}

// Quebra em linhas que caibam em wrapWidth. Unidade a unidade (palavras e runs de
// espaços), medindo cada uma com o measureText do contexto: as linhas são só isto
// porque o texto do iGUI não tem kerning, e as fronteiras são sempre bytes de
// início de codepoint (0x20 e 0x0A nunca aparecem como byte de continuação), por
// isso os limites UTF-8 ficam intactos. Uma palavra maior que a linha inteira é
// partida, e aí cada pedaço acaba num limite de codepoint.
void Context::wrapText(StringView text, float wrapWidth, ct::Vector<StringView>& lines) const
{
    lines.clear();
    const StringView::size_type size = text.size();
    if (size == 0u) return;

    if (!(wrapWidth > 0.0f))
    {
        StringView::size_type start = 0u;
        for (StringView::size_type i = 0u; i <= size; ++i)
        {
            if (i == size || text[i] == '\n')
            {
                lines.push_back(StringView(text.data() + start, i - start));
                start = i + 1u;
            }
        }
        return;
    }

    StringView::size_type lineStart = 0u;
    StringView::size_type lastSpace = StringView::npos;
    float width = 0.0f;
    StringView::size_type i = 0u;
    while (i < size)
    {
        if (text[i] == '\n')
        {
            lines.push_back(StringView(text.data() + lineStart, i - lineStart));
            lineStart = i + 1u;
            width = 0.0f;
            lastSpace = StringView::npos;
            ++i;
            continue;
        }

        StringView::size_type unitEnd = i;
        const bool space = text[i] == ' ';
        if (space)
        {
            while (unitEnd < size && text[unitEnd] == ' ') ++unitEnd;
        }
        else
        {
            while (unitEnd < size && text[unitEnd] != ' ' && text[unitEnd] != '\n') ++unitEnd;
        }
        const float unitWidth =
                measureText(theme_.font, StringView(text.data() + i, unitEnd - i), scaledFontSize())
                        .width;

        if (i == lineStart)
        {
            if (space)
            {
                lastSpace = i;
                width += unitWidth;
                i = unitEnd;
                continue;
            }
            if (width + unitWidth <= wrapWidth)
            {
                width += unitWidth;
                i = unitEnd;
                continue;
            }
            i = wrapLongWord(text, unitEnd, i, wrapWidth, lines);
            lineStart = i;
            width = 0.0f;
            lastSpace = StringView::npos;
            continue;
        }

        if (width + unitWidth <= wrapWidth)
        {
            if (space) lastSpace = i;
            width += unitWidth;
            i = unitEnd;
            continue;
        }

        if (space)
        {
            lines.push_back(StringView(text.data() + lineStart, i - lineStart));
            if (unitEnd < size && text[unitEnd] == '\n') ++unitEnd;
            lineStart = unitEnd;
            width = 0.0f;
            lastSpace = StringView::npos;
            i = unitEnd;
            continue;
        }

        if (lastSpace != StringView::npos && lastSpace > lineStart)
        {
            lines.push_back(StringView(text.data() + lineStart, lastSpace - lineStart));
            lineStart = lastSpace;
            while (lineStart < size && text[lineStart] == ' ') ++lineStart;
            width = 0.0f;
            lastSpace = StringView::npos;
            i = lineStart;
            continue;
        }

        lines.push_back(StringView(text.data() + lineStart, i - lineStart));
        lineStart = i;
        width = 0.0f;
        lastSpace = StringView::npos;
    }

    if (lineStart < size || (size > 0u && text[size - 1u] == '\n'))
        lines.push_back(StringView(text.data() + lineStart, size - lineStart));
}

void Context::textDisabled(StringView text)
{
    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    const float frameOffset = textFrameOffset(metrics);
    textItem(text, theme_.textDisabled,
            Vec2(layout_.cursor.x - layout_.origin.x,
                    layout_.cursor.y + frameOffset - layout_.origin.y));
    advanceLayout(Rect(layout_.cursor.x, layout_.cursor.y, metrics.width, metrics.height));
}

void Context::textColored(StringView text, const Color& color)
{
    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    const float frameOffset = textFrameOffset(metrics);
    textItem(text, color,
            Vec2(layout_.cursor.x - layout_.origin.x,
                    layout_.cursor.y + frameOffset - layout_.origin.y));
    advanceLayout(Rect(layout_.cursor.x, layout_.cursor.y, metrics.width, metrics.height));
}

void Context::textWrapped(StringView text, float wrapWidth)
{
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    if (!window || !drawList) return;
    float resolvedWrap = wrapWidth;
    if (!(resolvedWrap > 0.0f))
    {
        const float position = textWrapStack_.empty() ? 0.0f : textWrapStack_.back();
        if (position > 0.0f)
        {
            resolvedWrap = position - (layout_.cursor.x - layout_.origin.x);
            if (!(resolvedWrap > scaledFontSize())) resolvedWrap = scaledFontSize();
        }
        else
            resolvedWrap = availableWidth();
    }
    ct::Vector<StringView> lines;
    wrapText(text, resolvedWrap, lines);

    const TextMetrics lineMetrics = measureText(theme_.font, StringView("X"), scaledFontSize());
    const float lineHeight = lineMetrics.height > 0.0f ? lineMetrics.height : scaledFontSize();
    float y = layout_.cursor.y;
    float widest = 0.0f;
    for (ct::Vector<StringView>::size_type i = 0u; i < lines.size(); ++i)
    {
        textItem(lines[i], theme_.labelText,
                Vec2(layout_.cursor.x - layout_.origin.x, y - layout_.origin.y));
        const float lineWidth = measureText(theme_.font, lines[i], scaledFontSize()).width;
        if (lineWidth > widest) widest = lineWidth;
        y += lineHeight;
    }
    advanceLayout(Rect(layout_.cursor.x, layout_.cursor.y, widest,
            lineHeight * static_cast<float>(lines.size())));
}

void Context::pushTextWrapPos(float wrapX)
{
    textWrapStack_.push_back(wrapX > 0.0f && wrapX < 1.0e30f ? wrapX : 0.0f);
}

void Context::popTextWrapPos()
{
    if (!textWrapStack_.empty()) textWrapStack_.pop_back();
}

void Context::labelText(StringView label, StringView value)
{
    DrawList* drawList = currentDrawList();
    if (!currentWindow() || !drawList) return;
    const StringView text = visibleLabel(label);
    const TextMetrics metrics = measureText(theme_.font, text, scaledFontSize());
    const float beside = text.empty() ? 0.0f : theme_.itemSpacing + metrics.width;
    float width = calcItemWidth();
    // An item that fills the row leaves room for its own label.
    if (width + beside > availableWidth())
        width = larger(availableWidth() - beside, scaledFontSize());
    const Rect bounds(layout_.cursor.x, layout_.cursor.y, width + beside, scaledWidgetHeight());
    const Rect rect = contentRect(Rect(bounds.x - layout_.origin.x, bounds.y - layout_.origin.y,
            bounds.width, bounds.height));
    const Rect clip = contentClip();
    itemHovered(rect, clip, makeWidgetId(label));
    const float textY = rect.y + (rect.height - scaledFontSize()) * 0.5f;
    drawText(*drawList, theme_.font, value, Vec2(rect.x, textY), scaledFontSize(),
            theme_.labelText, intersect(Rect(rect.x, rect.y, width, rect.height), clip));
    if (!text.empty())
        drawText(*drawList, theme_.font, text, Vec2(rect.x + width + theme_.itemSpacing, textY),
                scaledFontSize(), theme_.labelText, clip);
    advanceLayout(bounds);
}

void Context::bulletText(StringView text, float wrapWidth)
{
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    if (!window || !drawList) return;

    const float indent = scaledFontSize() * 1.15f;
    const float resolvedWrap = wrapWidth > 0.0f ? wrapWidth : availableWidth() - indent;
    ct::Vector<StringView> lines;
    wrapText(text, resolvedWrap, lines);

    const TextMetrics lineMetrics = measureText(theme_.font, StringView("X"), scaledFontSize());
    const float lineHeight = lineMetrics.height > 0.0f ? lineMetrics.height : scaledFontSize();
    const float radius = scaledFontSize() * 0.18f > 1.0f ? scaledFontSize() * 0.18f : 1.0f;
    drawCircleFilled(Vec2(layout_.cursor.x - layout_.origin.x + radius,
                             layout_.cursor.y - layout_.origin.y + lineHeight * 0.5f),
            radius, theme_.labelText);

    float y = layout_.cursor.y;
    float widest = 0.0f;
    for (ct::Vector<StringView>::size_type i = 0u; i < lines.size(); ++i)
    {
        textItem(lines[i], theme_.labelText,
                Vec2(layout_.cursor.x + indent - layout_.origin.x, y - layout_.origin.y));
        const float lineWidth = measureText(theme_.font, lines[i], scaledFontSize()).width;
        if (lineWidth > widest) widest = lineWidth;
        y += lineHeight;
    }
    advanceLayout(Rect(layout_.cursor.x, layout_.cursor.y, indent + widest,
            lineHeight * static_cast<float>(lines.size())));
}

void Context::sameLine(float spacingValue)
{
    if (!layout_.hasLastItem) return;
    const float itemSpacing = spacingValue >= 0.0f ? spacingValue : theme_.itemSpacing;
    layout_.cursor.x = layout_.lastItem.x + layout_.lastItem.width + itemSpacing;
    layout_.cursor.y = layout_.lastItem.y;
}

void Context::newLine()
{
    if (layout_.cursor.x <= layout_.baseOriginX + 0.5f) return;
    layout_.cursor.x = layout_.baseOriginX;
    if (layout_.hasLastItem)
    {
        float bottom = layout_.lastItem.y + layout_.lastItem.height;
        if (layout_.lineTop + layout_.lineHeight > bottom)
            bottom = layout_.lineTop + layout_.lineHeight;
        layout_.cursor.y = bottom + theme_.itemSpacing;
    }
}

void Context::beginGroup()
{
    if (!currentWindow()) return;
    const bool active = layout_.groupDepth < 16;
    GroupState group;
    group.originX = layout_.origin.x;
    group.baseOriginX = layout_.baseOriginX;
    group.nextItemWidth = layout_.nextItemWidth;
    group.hasLastItem = layout_.hasLastItem;
    group.lineTop = layout_.lineTop;
    group.lineHeight = layout_.lineHeight;
    group.start = layout_.cursor;
    group.extent = layout_.cursor;
    group.nesting = layoutNesting();
    group.active = active;
    groups_.push_back(group);
    if (scopes_) openScope(ScopeGroup);
    ++layout_.groupDepth;
    if (!active) return;
    layout_.origin.x = group.start.x;
    layout_.baseOriginX = group.start.x;
    layout_.hasLastItem = false;
    layout_.nextItemWidth = 0.0f;
    layout_.lineTop = group.start.y;
    layout_.lineHeight = 0.0f;
}

void Context::endGroup()
{
    if (scopes_ && !closeScope(ScopeGroup)) return;
    if (!currentWindow() || groups_.empty()) return;
    const GroupState group = groups_.back();
    groups_.pop_back();
    if (layout_.groupDepth > 0) --layout_.groupDepth;
    if (!group.active) return;
    // O layout de fora volta antes de o grupo entrar nele: o grupo é UM item.
    layout_.origin.x = group.originX;
    layout_.baseOriginX = group.baseOriginX;
    layout_.nextItemWidth = group.nextItemWidth;
    layout_.hasLastItem = group.hasLastItem;
    layout_.lineTop = group.lineTop;
    layout_.lineHeight = group.lineHeight;
    layout_.cursor = group.start;

    const Rect bounds(group.start.x, group.start.y, group.extent.x - group.start.x,
            group.extent.y - group.start.y);
    advanceLayout(bounds);
    setItemHoverRect(bounds);
}

void Context::setNextItemWidth(float width)
{
    layout_.nextItemWidth = width > 0.0f ? width : 0.0f;
}

void Context::pushItemWidth(float width)
{
    // A largura do bloco de dentro herda a de fora quando ele não define nenhuma
    // (width 0 é "a que sobra" em everything menos aqui, onde é "a de fora"), e o
    // pop devolve exactamente a de fora: é uma pilha, e não uma guarda só.
    if (layout_.itemWidthDepth >= 8) return;
    const float inherited =
            layout_.itemWidthDepth > 0 ? layout_.itemWidthStack[layout_.itemWidthDepth - 1] : 0.0f;
    layout_.itemWidthStack[layout_.itemWidthDepth++] = width > 0.0f ? width : inherited;
}

void Context::popItemWidth()
{
    if (layout_.itemWidthDepth > 0) --layout_.itemWidthDepth;
}

float Context::calcItemWidth() const
{
    if (layout_.nextItemWidth <= 0.0f && layout_.itemWidthDepth == 0 && layoutNesting() == 0u &&
            tabContentDepth_ == 0 && dockPanelStack_.empty())
    {
        // Filling a window that takes the size of its content has no answer.
        const WindowState* window = currentWindow();
        if (window && window->autoResize)
        {
            fillEdgeSet_ = false;
            return larger(scaledFontSize() * 16.0f, window->minimumSize.x - theme_.windowPadding * 2.0f);
        }
    }
    if (layout_.nextItemWidth > 0.0f) return layout_.nextItemWidth;
    if (layout_.itemWidthDepth > 0 && layout_.itemWidthStack[layout_.itemWidthDepth - 1] > 0.0f)
        return layout_.itemWidthStack[layout_.itemWidthDepth - 1];
    return availableWidth();
}

void Context::spacing(float pixels)
{
    if (pixels > 0.0f) layout_.cursor.y += pixels;
}

void Context::dummy(float width, float height)
{
    if (!currentWindow() || width <= 0.0f || height <= 0.0f) return;
    advanceLayout(Rect(layout_.cursor.x, layout_.cursor.y, width, height));
}

void Context::indent(float pixels)
{
    if (!currentWindow() || pixels <= 0.0f) return;
    if (logOut_) ++logDepth_;
    layout_.origin.x += pixels;
    layout_.cursor.x = layout_.origin.x;
    layout_.hasLastItem = false;
}

void Context::unindent(float pixels)
{
    if (!currentWindow() || pixels <= 0.0f) return;
    if (logOut_ && logDepth_ > 0) --logDepth_;
    const float nextOrigin = layout_.origin.x - pixels;
    layout_.origin.x = nextOrigin > layout_.baseOriginX ? nextOrigin : layout_.baseOriginX;
    layout_.cursor.x = layout_.origin.x;
    layout_.hasLastItem = false;
}

void Context::separator(float thickness)
{
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    if (!window || !drawList || thickness <= 0.0f) return;
    const Rect clip = contentClip();
    const Rect line(layout_.cursor.x, layout_.cursor.y, availableWidth(), thickness);
    drawList->addRectFilled(line, theme_.titleBarBackground, clip);
    logRule();
    advanceLayout(line);
}

void Context::separatorText(StringView text, float width)
{
    WindowState* window = currentWindow();
    DrawList* drawList = currentDrawList();
    if (!window || !drawList) return;

    const Rect clip = contentClip();
    const StringView visible = visibleLabel(text);
    const TextMetrics metrics = measureText(theme_.font, visible, scaledFontSize());
    const float available = availableWidth();
    const float resolvedWidth = width > 0.0f && width < available ? width : available;
    const float lineY = layout_.cursor.y + metrics.height * 0.5f;
    decorateLog("--- ", " ---");
    drawText(*drawList, theme_.font, visible, layout_.cursor, scaledFontSize(), theme_.labelText,
            clip);
    const float lineX = layout_.cursor.x + metrics.width + theme_.windowPadding;
    if (resolvedWidth > lineX - layout_.cursor.x)
        drawList->addRectFilled(
                Rect(lineX, lineY, resolvedWidth - (lineX - layout_.cursor.x), 1.0f),
                theme_.titleBarBackground, clip);
    advanceLayout(Rect(layout_.cursor.x, layout_.cursor.y, resolvedWidth, metrics.height));
}

void Context::setCursor(const Vec2& localPosition)
{
    layout_.cursor = Vec2(layout_.origin.x + localPosition.x, layout_.origin.y + localPosition.y);
    layout_.hasLastItem = false;
}

Vec2 Context::cursor() const
{
    return Vec2(layout_.cursor.x - layout_.origin.x, layout_.cursor.y - layout_.origin.y);
}

float Context::availableHeight() const
{
    const WindowState* window = currentWindow();
    if (!window) return 0.0f;
    float bottom = 0.0f;
    if (comboContentOpen_) bottom = comboContentClip_.y + comboContentClip_.height;
    else if (popupContentDepth_ > 0)
        bottom = popupContentClip().y + popupContentClip().height;
    else
    {
        const float padding = window->useClientArea ? 0.0f : theme_.windowPadding;
        bottom = window->bounds.y + window->bounds.height - padding - window->scrollbarHeight;
        const bool childInside =
                !childStack_.empty() && childStack_.back().dockDepth >= dockPanelStack_.size();
        if (!dockPanelStack_.empty() && !childInside)
            bottom = dockPanelStack_.back().content.y + dockPanelStack_.back().content.height;
        else if (!childStack_.empty())
            bottom = childStack_.back().content.y + childStack_.back().content.height;
    }
    if (tableActive_ && table_->scrollY)
    {
        const float tableBottom = table_->bounds.y + table_->bounds.height - table_->barStripH;
        if (tableBottom < bottom) bottom = tableBottom;
    }
    if (tableActive_ && table_->hasOuterBottom && table_->container == tableContainer() &&
            table_->outerBottom < bottom)
        bottom = table_->outerBottom;
    return bottom > layout_.cursor.y ? bottom - layout_.cursor.y : 0.0f;
}

float Context::availableWidth() const
{
    const WindowState* window = currentWindow();
    if (!window) return 0.0f;
    float right = 0.0f;
    if (tooltipOpen_)
        right = childStack_.size() > tooltipChildDepth_
                        ? childStack_.back().content.x + childStack_.back().content.width -
                                  childStack_.back().scrollX
                        : layout_.origin.x + kTooltipItemWidth;
    else if (comboContentOpen_) right = layout_.origin.x + comboContentWidth_;
    else if (popupContentDepth_ > 0)
        right = layout_.origin.x + popupContentWidth();
    else
    {
        const float padding = window->useClientArea ? 0.0f : theme_.windowPadding;
        right = window->bounds.x + window->bounds.width - padding - window->scrollbarWidth -
                window->scrollX;
        const bool childInside =
                !childStack_.empty() && childStack_.back().dockDepth >= dockPanelStack_.size();
        if (!dockPanelStack_.empty() && !childInside)
            right = dockPanelStack_.back().content.x + dockPanelStack_.back().content.width;
        else if (!childStack_.empty())
            right = childStack_.back().content.x + childStack_.back().content.width -
                    childStack_.back().scrollX;
        if (tableActive_ && table_->columns > 0 && table_->column >= 0)
            right = tableColumnX(table_->column) + tableColumnWidth(table_->column);
        if (tabContentDepth_ > 0 && tabContent_[tabContentDepth_ - 1].active)
            right = tabContent_[tabContentDepth_ - 1].rect.x +
                    tabContent_[tabContentDepth_ - 1].rect.width;
        if (propertyRowActive_) right = propertyRow_.bounds.x + propertyRow_.bounds.width;
    }
    fillEdge_ = right;
    fillEdgeSet_ = true;
    return right > layout_.cursor.x ? right - layout_.cursor.x : 0.0f;
}

WidgetId Context::hashText(StringView text)
{
    text = idLabel(text);
    uint64_t hash = 1469598103934665603ull;
    for (StringView::size_type i = 0; i < text.size(); ++i)
    {
        hash ^= static_cast<uint8_t>(text[i]);
        hash *= 1099511628211ull;
    }
    return hash == InvalidWidgetId ? 1u : hash;
}

WidgetId Context::combineIds(WidgetId a, WidgetId b)
{
    uint64_t hash = a ^ 0x9e3779b97f4a7c15ull;
    hash ^= b + 0x9e3779b97f4a7c15ull + (hash << 6) + (hash >> 2);
    return hash == InvalidWidgetId ? 1u : hash;
}

WidgetId Context::makeWidgetId(StringView labelText) const
{
    if (debug_) debugLabel(labelText);
    const WidgetId parent = idStack_.empty() ? InvalidWidgetId : idStack_.back();
    const WidgetId id = combineIds(parent, hashText(labelText));
    if (idTool_ && id == idTool_->target)
    {
        idTool_->item.id = id;
        copyName(idTool_->item.name, labelText);
    }
    return id;
}

void Context::dropPointer()
{
    for (uint32_t i = 0u; i < 3u; ++i)
    {
        pointer_.down[i] = false;
        pointer_.pressed[i] = false;
        pointer_.released[i] = false;
    }
    // Far from everything, so that nothing stays lit under it.
    pointer_.position = Vec2(-1.0e6f, -1.0e6f);
    pointer_.previousPosition = pointer_.position;
    activeWidget_ = InvalidWidgetId;
    dockDragSpace_ = InvalidWidgetId;
    dockDragTab_ = InvalidWidgetId;
    draggingWindow_ = WindowHandle();
    resizingWindow_ = WindowHandle();
    dragDrop_ = DragDropState();
    tableResize_ = TableResizeState();
}

void Context::dropKeyboard()
{
    for (bool& down: keyDown_) down = false;
    focusedWidget_ = InvalidWidgetId;
    textInputWidget_ = InvalidWidgetId;
    preEdit_.clear();
}

void Context::drawPointerCursor()
{
    const Vec2 at = pointer_.position;
    const Rect clip(0.0f, 0.0f, frame_.displaySize.x, frame_.displaySize.y);
    if (!contains(clip, at)) return;
    const Color light(255u, 255u, 255u, 255u);
    const Color dark(0u, 0u, 0u, 255u);
    // Two passes, the wider one dark, make the outline.
    const auto stroke = [&](const Vec2* points, int count)
    {
        for (int pass = 0; pass < 2; ++pass)
            for (int i = 0; i + 1 < count; i += 2)
                frameDrawList_.addLine(Vec2(at.x + points[i].x, at.y + points[i].y),
                        Vec2(at.x + points[i + 1].x, at.y + points[i + 1].y),
                        pass == 0 ? dark : light, clip, pass == 0 ? 4.0f : 2.0f);
    };
    switch (pointerCursor_)
    {
        case PointerCursor::None: return;
        case PointerCursor::Arrow:
        case PointerCursor::Hand:
        {
            // The hand is the arrow with a dot: the shape says "this can be pressed".
            const Vec2 head[] = {at, Vec2(at.x + 12.0f, at.y + 12.0f), Vec2(at.x + 5.0f, at.y + 12.5f),
                Vec2(at.x, at.y + 17.0f)};
            const Vec2 fill[] = {Vec2(at.x + 1.2f, at.y + 2.8f), Vec2(at.x + 9.4f, at.y + 11.0f),
                Vec2(at.x + 4.6f, at.y + 11.4f), Vec2(at.x + 1.2f, at.y + 14.4f)};
            const int parts[2][3] = {{0, 1, 2}, {0, 2, 3}};
            for (int pass = 0; pass < 2; ++pass)
                for (const int(&part)[3]: parts)
                {
                    const Vec2* p = pass == 0 ? head : fill;
                    const Vec2 triangle[] = {p[part[0]], p[part[1]], p[part[2]]};
                    frameDrawList_.addPolygonFilled(Span<const Vec2>(triangle),
                            pass == 0 ? dark : light, clip);
                }
            if (pointerCursor_ == PointerCursor::Hand)
            {
                const Vec2 dot(at.x + 13.0f, at.y + 17.0f);
                frameDrawList_.addCircleFilled(dot, 4.0f, dark, clip);
                frameDrawList_.addCircleFilled(dot, 2.6f, light, clip);
            }
            return;
        }
        case PointerCursor::TextInput:
        {
            const Vec2 lines[] = {Vec2(0.0f, -8.0f), Vec2(0.0f, 8.0f), Vec2(-3.0f, -8.0f),
                Vec2(3.0f, -8.0f), Vec2(-3.0f, 8.0f), Vec2(3.0f, 8.0f)};
            return stroke(lines, 6);
        }
        case PointerCursor::Crosshair:
        {
            const Vec2 lines[] = {Vec2(-9.0f, 0.0f), Vec2(-3.0f, 0.0f), Vec2(3.0f, 0.0f),
                Vec2(9.0f, 0.0f), Vec2(0.0f, -9.0f), Vec2(0.0f, -3.0f), Vec2(0.0f, 3.0f),
                Vec2(0.0f, 9.0f)};
            return stroke(lines, 8);
        }
        case PointerCursor::NotAllowed:
        {
            const Vec2 ring[] = {Vec2(8.0f, 0.0f), Vec2(5.7f, 5.7f), Vec2(0.0f, 8.0f),
                Vec2(-5.7f, 5.7f), Vec2(-8.0f, 0.0f), Vec2(-5.7f, -5.7f), Vec2(0.0f, -8.0f),
                Vec2(5.7f, -5.7f)};
            Vec2 lines[18];
            for (int i = 0; i < 8; ++i)
            {
                lines[i * 2] = ring[i];
                lines[i * 2 + 1] = ring[(i + 1) % 8];
            }
            lines[16] = ring[5];
            lines[17] = ring[1];
            return stroke(lines, 18);
        }
        case PointerCursor::ResizeHorizontal:
        case PointerCursor::ResizeVertical:
        case PointerCursor::Move: break;
    }
    const Vec2 across[] = {Vec2(-9.0f, 0.0f), Vec2(9.0f, 0.0f), Vec2(-9.0f, 0.0f), Vec2(-5.0f, -4.0f),
        Vec2(-9.0f, 0.0f), Vec2(-5.0f, 4.0f), Vec2(9.0f, 0.0f), Vec2(5.0f, -4.0f), Vec2(9.0f, 0.0f),
        Vec2(5.0f, 4.0f)};
    Vec2 upright[10];
    for (int i = 0; i < 10; ++i) upright[i] = Vec2(across[i].y, across[i].x);
    if (pointerCursor_ != PointerCursor::ResizeVertical) stroke(across, 10);
    if (pointerCursor_ != PointerCursor::ResizeHorizontal) stroke(upright, 10);
}

namespace
{
const char* const kScopeNames[] = {"window", "child", "tab bar", "tab item", "multi-select", "popup",
    "combo", "menu bar", "menu", "submenu", "tooltip", "drag preview", "dock space", "dock panel",
    "virtual list", "virtual table", "virtual tree", "table", "property row", "group", "disabled",
    "id", "item flag"};
} // namespace

int Context::errorCount() const
{
    return scopes_ ? scopes_->count : 0;
}

ContextError Context::lastError() const
{
    return scopes_ ? scopes_->last : ContextError();
}

void Context::setErrorHandler(ErrorHandler handler, void* user)
{
    errorHandler_ = handler;
    errorUser_ = user;
}

void Context::noteError(DebugEvent kind, const char* scope, const char* label)
{
    const uint64_t key = combineIds(combineIds(hashText(scope), hashText(label)),
            static_cast<uint64_t>(kind));
    for (uint64_t told: scopes_->now)
        if (told == key) return;
    scopes_->now.push_back(key);
    for (uint64_t told: scopes_->before)
        if (told == key) return;
    ContextError error;
    error.frame = frameNumber_;
    error.kind = kind;
    error.scope = scope;
    copyName(error.label, label);
    scopes_->last = error;
    ++scopes_->count;
    if (debug_)
    {
        char text[24];
        snprintf(text, sizeof(text), label[0] ? "%s '%s'" : "%s", scope, label);
        DebugState::Seen& item = debug_->seen[key];
        for (int i = 0; i < 24; ++i) item.label[i] = text[i];
        debugNote(kind, key);
    }
    if (errorHandler_) errorHandler_(error, errorUser_);
}

void Context::openScope(int kind, StringView label)
{
    Scopes::Entry entry;
    entry.kind = kind;
    copyName(entry.label, label);
    entry.colors = styleColorDepth_;
    entry.vars = styleVarDepth_;
    entry.fonts = fontDepth_;
    entry.wraps = textWrapStack_.size();
    entry.tabs = tabOrderStack_.size();
    entry.repeats = buttonRepeat_.size();
    scopes_->stack.push_back(entry);
}

// False when no such scope is open: the caller is an end without a begin.
bool Context::closeScope(int kind)
{
    size_t at = scopes_->stack.size();
    while (at > 0u && scopes_->stack[at - 1u].kind != kind &&
            scopes_->stack[at - 1u].kind != ScopeWindow)
        --at;
    if (at == 0u || scopes_->stack[at - 1u].kind != kind)
    {
        if (kind != ScopeWindow) noteError(DebugEvent::Unopened, kScopeNames[kind], "");
        return false;
    }
    closeScopesDownTo(at);
    if (kind == ScopeWindow || kind == ScopeChild || kind == ScopePopup || kind == ScopeTooltip)
        unwindStyle(at);
    scopes_->stack.pop_back();
    return true;
}

// Ends what was left open above that depth, innermost first.
void Context::closeScopesDownTo(size_t depth)
{
    while (scopes_->stack.size() > depth)
    {
        const size_t size = scopes_->stack.size();
        const Scopes::Entry entry = scopes_->stack.back();
        noteError(DebugEvent::Unclosed, kScopeNames[entry.kind], entry.label);
        endScope(entry.kind);
        if (scopes_->stack.size() >= size) scopes_->stack.pop_back();
    }
}

void Context::endScope(int kind)
{
    switch (kind)
    {
        case ScopeWindow: return endWindow();
        case ScopeChild: return endChild();
        case ScopeTabBar: return endTabBar();
        case ScopeTabItem: return endTabItem();
        case ScopeMultiSelect: return endMultiSelect();
        case ScopePopup: return endPopup();
        case ScopeCombo: return endCombo();
        case ScopeMenuBar: return endMenuBar();
        case ScopeMenu: return endMenu();
        case ScopeSubMenu: return endSubMenu();
        case ScopeTooltip: return endTooltip();
        case ScopeDragPreview: return endDragPreview();
        case ScopeDockSpace: return endDockSpace();
        case ScopeDockPanel: return endDockPanel();
        case ScopeVirtualList: return endVirtualList();
        case ScopeVirtualTable: return endVirtualTable();
        case ScopeVirtualTree: return endVirtualTree();
        case ScopeTable: return endTable();
        case ScopePropertyRow: return endPropertyRow();
        case ScopeGroup: return endGroup();
        case ScopeDisabled: return endDisabled();
        case ScopeId: return popId();
        case ScopeItemFlag: return popItemFlag();
        default: return;
    }
}

// Style pushes the scope at depth - 1 did not pop; 0 is the frame.
void Context::unwindStyle(size_t depth)
{
    const Scopes::Entry base = depth > 0u ? scopes_->stack[depth - 1u] : Scopes::Entry();
    const auto left = [&](bool more, const char* name)
    {
        if (more) noteError(DebugEvent::Unclosed, name, base.label);
        return more;
    };
    if (left(styleColorDepth_ > base.colors, "style colour"))
        popStyleColor(styleColorDepth_ - base.colors);
    if (left(styleVarDepth_ > base.vars, "style var")) popStyleVar(styleVarDepth_ - base.vars);
    if (left(fontDepth_ > base.fonts, "font")) popFont(fontDepth_ - base.fonts);
    if (left(textWrapStack_.size() > base.wraps, "text wrap"))
        while (textWrapStack_.size() > base.wraps) textWrapStack_.pop_back();
    if (left(tabOrderStack_.size() > base.tabs, "tab order"))
        while (tabOrderStack_.size() > base.tabs) tabOrderStack_.pop_back();
    if (left(buttonRepeat_.size() > base.repeats, "button repeat"))
        while (buttonRepeat_.size() > base.repeats) buttonRepeat_.pop_back();
}

void Context::pushItemFlag(unsigned flags, bool on)
{
    if (scopes_) openScope(ScopeItemFlag);
    ItemFlagPush push;
    push.bits = itemFlagBits_;
    push.undo = flags & (ItemFlags::NoTabStop | ItemFlags::ButtonRepeat);
    if (on) push.undo |= flags & ItemFlags::Disabled;
    const unsigned own = flags & (ItemFlags::NoNav | ItemFlags::AllowDuplicateId |
                                         ItemFlags::KeepMenuOpen);
    itemFlagBits_ = on ? itemFlagBits_ | own : itemFlagBits_ & ~own;
    if ((push.undo & ItemFlags::NoTabStop) != 0u) tabOrderStack_.push_back(on ? -1 : 0);
    if ((push.undo & ItemFlags::ButtonRepeat) != 0u) buttonRepeat_.push_back(on);
    if ((push.undo & ItemFlags::Disabled) != 0u)
    {
        ++disabledDepth_;
        applyDisabledFade();
    }
    // Its own pushes are not leaks of the scope around it.
    itemFlagStack_.push_back(push);
}

void Context::popItemFlag()
{
    if (scopes_ && !closeScope(ScopeItemFlag)) return;
    if (itemFlagStack_.empty()) return;
    const ItemFlagPush push = itemFlagStack_.back();
    itemFlagStack_.pop_back();
    itemFlagBits_ = push.bits;
    if ((push.undo & ItemFlags::NoTabStop) != 0u && !tabOrderStack_.empty())
        tabOrderStack_.pop_back();
    if ((push.undo & ItemFlags::ButtonRepeat) != 0u && !buttonRepeat_.empty())
        buttonRepeat_.pop_back();
    if ((push.undo & ItemFlags::Disabled) != 0u && disabledDepth_ > 0u)
    {
        --disabledDepth_;
        applyDisabledFade();
    }
}

unsigned Context::currentItemFlags() const
{
    unsigned flags = itemFlagBits_;
    if (disabledDepth_ > 0u) flags |= ItemFlags::Disabled;
    if (!tabOrderStack_.empty() && tabOrderStack_.back() < 0) flags |= ItemFlags::NoTabStop;
    if (!buttonRepeat_.empty() && buttonRepeat_.back()) flags |= ItemFlags::ButtonRepeat;
    return flags;
}

void Context::setDebugLog(bool enabled)
{
    if (enabled == (debug_ != nullptr)) return;
    if (!enabled)
    {
        delete debug_;
        debug_ = nullptr;
        return;
    }
    debug_ = new DebugState();
    // What is already open or focused is not news.
    debug_->active = activeWidget_;
    debug_->focused = focusedWidget_;
    debug_->popupCount = debugPopups(debug_->popups);
    debug_->topZ = nextZOrder_ - 1u;
}

void Context::clearDebugLog()
{
    if (!debug_) return;
    debug_->head = 0;
    debug_->count = 0;
    debug_->clashFrames.clear();
}

int Context::debugLogCount() const
{
    return debug_ ? debug_->count : 0;
}

DebugEntry Context::debugLogEntry(int index) const
{
    if (!debug_ || index < 0 || index >= debug_->count) return DebugEntry();
    return debug_->ring[(debug_->head + index) % DebugState::kCapacity];
}

void Context::debugLabel(StringView text) const
{
    copyName(debug_->pending, visibleLabel(text));
}

void Context::debugNote(DebugEvent kind, WidgetId id)
{
    debug_->add(frameNumber_, kind, id);
}

// An id seen again by the same entry point is a second item: a widget asks each
// of them once a frame, however many it goes through.
void Context::debugSubmit(WidgetId id, unsigned role)
{
    if (debug_->query || tooltipOpen_ || id == InvalidWidgetId ||
            (itemFlagBits_ & ItemFlags::AllowDuplicateId) != 0u)
        return;
    DebugState::Seen& item = debug_->seen[id];
    // A bar or a grip has no name of its own to take.
    if (role < 8u && debug_->pending[0] != '\0')
    {
        for (int i = 0; i < 24; ++i) item.label[i] = debug_->pending[i];
        debug_->pending[0] = '\0';
    }
    const bool again = (item.roles & role) != 0u;
    item.roles |= role;
    if (!again) return;
    uint64_t* last = debug_->clashFrames.find(id);
    const bool news = !last || *last + 1u < frameNumber_;
    debug_->clashFrames[id] = frameNumber_;
    if (news) debugNote(DebugEvent::IdClash, id);
}

int Context::debugPopups(WidgetId* out) const
{
    int count = 0;
    for (int i = 0; i < popupDepth_; ++i)
        if (popups_[i].open) out[count++] = popups_[i].id;
    if (openCombo_ != InvalidWidgetId) out[count++] = openCombo_;
    if (openMenu_ != InvalidWidgetId) out[count++] = openMenu_;
    if (openContextMenu_ != InvalidWidgetId) out[count++] = openContextMenu_;
    return count;
}

void Context::debugEndFrame()
{
    DebugState& log = *debug_;
    if (log.active != activeWidget_)
    {
        if (log.active != InvalidWidgetId) debugNote(DebugEvent::Deactivated, log.active);
        if (activeWidget_ != InvalidWidgetId) debugNote(DebugEvent::Activated, activeWidget_);
        log.active = activeWidget_;
    }
    if (log.focused != focusedWidget_)
    {
        debugNote(DebugEvent::FocusChanged, focusedWidget_);
        log.focused = focusedWidget_;
    }

    WidgetId open[DebugState::kPopups];
    const int openCount = debugPopups(open);
    for (int i = 0; i < log.popupCount; ++i)
    {
        bool still = false;
        for (int j = 0; j < openCount; ++j) still = still || open[j] == log.popups[i];
        if (!still) debugNote(DebugEvent::PopupClosed, log.popups[i]);
    }
    for (int j = 0; j < openCount; ++j)
    {
        bool was = false;
        for (int i = 0; i < log.popupCount; ++i) was = was || log.popups[i] == open[j];
        if (!was) debugNote(DebugEvent::PopupOpened, open[j]);
    }
    for (int j = 0; j < openCount; ++j) log.popups[j] = open[j];
    log.popupCount = openCount;

    for (ct::Vector<WindowHandle>::size_type i = windowOrder_.size(); i > 0u; --i)
    {
        const WindowState* window = windows_.get(windowOrder_[i - 1u]);
        if (!window || !window->open || window->lastFrame != frameNumber_ ||
                windowOrder_[i - 1u] == mainMenuBarWindow_)
            continue;
        if (window->zOrder > log.topZ)
        {
            debugLabel(window->title);
            DebugState::Seen& item = log.seen[window->id];
            for (int c = 0; c < 24; ++c) item.label[c] = log.pending[c];
            log.pending[0] = '\0';
            debugNote(DebugEvent::WindowRaised, window->id);
        }
        log.topZ = window->zOrder;
        break;
    }
}

void Context::consumeEvents()
{
    pointer_.previousPosition = pointer_.position;
    const uint32_t left = buttonIndex(PointerButton::Left);
    while (!events_.empty())
    {
        const Event event = events_.front();
        events_.pop_front();
        if (!mouseInput_ &&
                (event.type == EventType::PointerMove || event.type == EventType::PointerDown ||
                        event.type == EventType::PointerUp || event.type == EventType::PointerWheel))
            continue;
        if (!keyboardInput_ &&
                (event.type == EventType::KeyDown || event.type == EventType::KeyUp ||
                        event.type == EventType::TextInput || event.type == EventType::TextEditing))
            continue;
        switch (event.type)
        {
            case EventType::PointerMove:
                if (pointer_.down[left] && (event.position.x != pointer_.position.x ||
                            event.position.y != pointer_.position.y))
                    splitterPointerMoved_ = true;
                if (pointer_.position.x != event.position.x ||
                        pointer_.position.y != event.position.y)
                    menuKeyboard_ = false;
                pointer_.position = event.position;
                for (uint32_t index = 0u; index < 3u; ++index)
                    if (pointer_.down[index]) trackDrag(index);
                break;
            case EventType::PointerDown:
            {
                const uint32_t index = buttonIndex(event.button);
                pointer_.position = event.position;
                pointer_.pressedPosition[index] = event.position;
                if (index == left) splitterPointerMoved_ = false;
                pointer_.down[index] = true;
                pointer_.pressed[index] = true;
                dragDistanceSquared_[index] = 0.0f;
                menuKeyboard_ = false;
                // Os modificadores do clique ficam presos ao clique: é o que a escolha
                // múltipla lê quando o item é carregado (ver beginMultiSelect).
                pointer_.pressedControl[index] = event.control;
                pointer_.pressedShift[index] = event.shift;
                if (clickEffect_)
                {
                    ClickRipple ripple;
                    ripple.position = event.position;
                    ripple.start = elapsedSeconds_;
                    ripple.button = index;
                    clickRipples_.push_back(ripple);
                }
                // Duplo clique: outra carregada do mesmo botão, perto no tempo e no
                // espaço desta. Depois de um duplo a contagem recomeça, para um triplo
                // não valer como dois.
                const double sinceLast = elapsedSeconds_ - lastPressSeconds_[index];
                const float dx = event.position.x - lastPressPosition_[index].x;
                const float dy = event.position.y - lastPressPosition_[index].y;
                const bool near = dx * dx + dy * dy <= doubleClickDistance_ * doubleClickDistance_;
                if (lastPressSeconds_[index] > 0.0 && sinceLast <= doubleClickInterval_ && near)
                {
                    doubleClicked_[index] = true;
                    lastPressSeconds_[index] = 0.0;
                }
                else
                {
                    lastPressSeconds_[index] = elapsedSeconds_ > 0.0 ? elapsedSeconds_ : 0.0001;
                    lastPressPosition_[index] = event.position;
                }
                break;
            }
            case EventType::PointerUp:
            {
                const uint32_t index = buttonIndex(event.button);
                pointer_.position = event.position;
                pointer_.releasedPosition[index] = event.position;
                if (pointer_.down[index]) trackDrag(index);
                pointer_.down[index] = false;
                pointer_.released[index] = true;
                break;
            }
            case EventType::PointerWheel:
                pointer_.wheelX += event.wheelX;
                pointer_.wheelY += event.wheelY;
                pointer_.wheelControl = event.control;
                break;
            case EventType::KeyDown:
            {
                const uint32_t keyIndex = static_cast<uint32_t>(event.key);
                if (keyIndex < KeyCodeLimit)
                {
                    keyPressed_[keyIndex] = true;
                    if (!keyDown_[keyIndex])
                    {
                        keyDownFrame_[keyIndex] = frameNumber_;
                        keyDownAt_[keyIndex] = elapsedSeconds_;
                    }
                    keyDown_[keyIndex] = true;
                    keyControl_[keyIndex] = event.control;
                    keyShift_[keyIndex] = event.shift;
                    keyAlt_[keyIndex] = event.alt;
                    keySuper_[keyIndex] = event.super;
                    // Somebody else's key: no navigation, editing or closing with it.
                    if (keyOwner_[keyIndex] != InvalidWidgetId &&
                            keyOwner_[keyIndex] != focusedWidget_)
                        break;
                }
                if (event.key == KeyCode::Backspace) backspacePressed_ = true;
                else if (event.key == KeyCode::Enter)
                    enterPressed_ = true;
                else if (event.key == KeyCode::Tab)
                {
                    if (navEnabled_ && event.control) windowStep_ = event.shift ? -1 : 1;
                    else
                    {
                        tabPressed_ = true;
                        tabShiftPressed_ = event.shift;
                    }
                }
                else if (event.key == KeyCode::Home)
                    homePressed_ = true;
                else if (event.key == KeyCode::End)
                    endPressed_ = true;
                else if (event.key == KeyCode::Up)
                    upPressed_ = true;
                else if (event.key == KeyCode::Down)
                    downPressed_ = true;
                else if (event.key == KeyCode::Left)
                    leftPressed_ = true;
                else if (event.key == KeyCode::Right)
                    rightPressed_ = true;
                else if (event.key == KeyCode::PageUp)
                    pageUpPressed_ = true;
                else if (event.key == KeyCode::PageDown)
                    pageDownPressed_ = true;
                else if (event.key == KeyCode::Escape)
                {
                    if (dragDrop_.active)
                    {
                        // The key ends the drag and nothing else
                        cancelDragDrop();
                        keyPressed_[keyIndex] = false;
                        break;
                    }
                    escapePressed_ = true;
                    openCombo_ = InvalidWidgetId;
                    openMenu_ = InvalidWidgetId;
                    openContextMenu_ = InvalidWidgetId;
                    closeSubMenus();
                    focusedWidget_ = InvalidWidgetId;
                    textInputWidget_ = InvalidWidgetId;
                    preEdit_.clear();
                }
                else if (event.control && (event.key == KeyCode::C || event.key == KeyCode::Insert))
                    copyRequested_ = true;
                else if ((event.control && event.key == KeyCode::V) || (event.shift && event.key == KeyCode::Insert))
                    pasteRequested_ = true;
                else if (event.control && event.key == KeyCode::Z)
                {
                    if (event.shift) redoRequested_ = true;
                    else undoRequested_ = true;
                }
                else if (event.control && event.key == KeyCode::Y)
                    redoRequested_ = true;
                break;
            }
            case EventType::KeyUp:
            {
                const uint32_t keyIndex = static_cast<uint32_t>(event.key);
                if (keyIndex < KeyCodeLimit)
                {
                    keyReleased_[keyIndex] = true;
                    keyDown_[keyIndex] = false;
                }
                break;
            }
            case EventType::TextInput:
                if (event.textLength != 0u)
                {
                    if (tabPressed_ && !textInputTakesTab_ && !focusOrder_.empty())
                    {
                        advanceFocus();
                        tabPressed_ = false;
                    }
                    textEvents_.push_back(event);
                    preEdit_.clear();
                }
                break;
            case EventType::TextEditing:
                if (textInputWidget_ != InvalidWidgetId && textInputWidget_ == focusedWidget_)
                {
                    preEdit_ = String(event.text, event.textLength);
                    preEditCursor_ = event.editCursor < event.textLength ? event.editCursor : event.textLength;
                    while (preEditCursor_ > 0u && preEditCursor_ < event.textLength &&
                            (static_cast<unsigned char>(event.text[preEditCursor_]) & 0xC0) == 0x80)
                        --preEditCursor_;
                }
                break;
            case EventType::FocusLost:
                for (bool& down: keyDown_) down = false;
                pointer_.down[0] = false;
                pointer_.down[1] = false;
                pointer_.down[2] = false;
                pointer_.pressed[0] = false;
                pointer_.pressed[1] = false;
                pointer_.pressed[2] = false;
                pointer_.released[0] = false;
                pointer_.released[1] = false;
                pointer_.released[2] = false;
                activeWidget_ = InvalidWidgetId;
                dockDragSpace_ = InvalidWidgetId;
                dockDragTab_ = InvalidWidgetId;
                draggingWindow_ = WindowHandle();
                resizingWindow_ = WindowHandle();
                focusedWidget_ = InvalidWidgetId;
                textInputWidget_ = InvalidWidgetId;
                preEdit_.clear();
                openCombo_ = InvalidWidgetId;
                dragDrop_ = DragDropState();
                tableResize_ = TableResizeState();
                break;
            case EventType::ViewportChanged:
                frame_.displaySize = event.viewportSize;
                frame_.dpiScale = event.dpiScale;
                break;
            case EventType::None:
                break;
        }
    }
}

WindowState* Context::currentWindow()
{
    return windows_.get(currentWindow_);
}

DrawList* Context::currentDrawList()
{
    // O corpo de um tooltip vai para a lista dele: é o que o põe por cima de
    // tudo sem tocar na janela onde o bloco foi submetido.
    if (tooltipOpen_) return dragPreviewOpen_ ? &dragDropDrawList_ : &tooltipDrawList_;
    // O corpo de um combo de conteúdo livre vai para a lista do popup: é ela que
    // sai à frente da caixa (que o endCombo desenhou na sobreposição da janela).
    if (comboContentOpen_) return &comboDrawList_;
    // O corpo de um modal tem lista própria: é o que o põe por cima de todas as
    // janelas e não só da que o abriu (ver beginPopupModal).
    if (popupContentIndex_ >= 0 && popups_[popupContentIndex_].modal) return &modalPopupDrawList_;
    WindowState* window = currentWindow();
    if (!window) return nullptr;
    // O que um menu aberto desenha (um slider, um child) vai para a sobreposição da
    // janela, que é onde os itens do menu estão: senão saía por baixo deles.
    if (popupContentDepth_ > 0) return &window->overlayDrawList;
    return &window->drawList;
}

void Context::applySolidStyle(DrawList& drawList)
{
    const TextProvider::SolidStyle solid =
            textProvider_ ? textProvider_->solidStyle() : TextProvider::SolidStyle();
    drawList.setSolidStyle(solid.texture, solid.uv);
}

void Context::beginDisabled()
{
    if (scopes_) openScope(ScopeDisabled);
    ++disabledDepth_;
    applyDisabledFade();
}

void Context::endDisabled()
{
    if (scopes_ && !closeScope(ScopeDisabled)) return;
    if (disabledDepth_ > 0u) --disabledDepth_;
    applyDisabledFade();
}

void Context::applyDisabledFade()
{
    // O fade é uma propriedade das listas deste frame, não do contexto: quem
    // desenha é a lista, e é a ela que o DrawList pergunta a cor (ver
    // DrawList::setDisabledFade). O fundo é o da janela, que é aquilo sobre o que
    // as widgets estão desenhadas.
    const bool enabled = disabledDepth_ > 0u;
    const Color background = theme_.windowBackground;
    frameDrawList_.setDisabledFade(enabled, background);
    dragDropDrawList_.setDisabledFade(enabled, background);
    toastDrawList_.setDisabledFade(enabled, background);
    modalDrawList_.setDisabledFade(enabled, background);
    tooltipDrawList_.setDisabledFade(enabled, background);
    tooltipBoxDrawList_.setDisabledFade(enabled, background);
    comboDrawList_.setDisabledFade(enabled, background);
    for (ct::SlotMap<WindowState>::iterator it = windows_.begin(); it != windows_.end(); ++it)
    {
        it->drawList.setDisabledFade(enabled, background);
        it->overlayDrawList.setDisabledFade(enabled, background);
    }
}

TextMetrics Context::measureText(FontId font, StringView text, float logicalSize) const
{
    return textProvider_ ? textProvider_->measureText(font, text, logicalSize)
                         : backend_.measureText(font, text, logicalSize, frame_.dpiScale);
}

void Context::drawText(DrawList& drawList, FontId font, StringView text, const Vec2& position,
        float logicalSize, const Color& color, const Rect& clip)
{
    if (logOut_) logRendered(text, position, logicalSize);
    // Text only goes down and right from its position.
    if (position.y > clip.y + clip.height + logicalSize ||
            position.x > clip.x + clip.width + logicalSize)
        return;
    if (!textProvider_ ||
            !textProvider_->appendText(drawList, font, text, position, logicalSize, color, clip))
        drawList.addText(text, position, font, logicalSize, color, clip);
}

bool Context::openLog(ct::String& out, LogTarget target, const LogOptions& options)
{
    if (logOut_) return false;
    if (target != LogTarget::String) out.clear();
    logOut_ = &out;
    logTarget_ = target;
    logOptions_ = options;
    logPrefix_ = logSuffix_ = "";
    logDepth_ = 0;
    logLineOpen_ = false;
    logWrote_ = false;
    return true;
}

void Context::logToString(ct::String& out, const LogOptions& options)
{
    openLog(out, LogTarget::String, options);
}

void Context::logToClipboard(const LogOptions& options)
{
    openLog(logBuffer_, LogTarget::Clipboard, options);
}

void Context::logToConsole(const LogOptions& options)
{
    openLog(logBuffer_, LogTarget::Console, options);
}

void Context::logToFile(StringView path, const LogOptions& options)
{
    if (openLog(logBuffer_, LogTarget::File, options)) logPath_ = String(path.data(), path.size());
}

void Context::logText(StringView text)
{
    if (!logOut_ || text.empty()) return;
    for (StringView::size_type i = 0u; i < text.size(); ++i) logOut_->push_back(text[i]);
    logLineOpen_ = text[text.size() - 1u] != '\n';
    logWrote_ = true;
}

bool Context::logFinish()
{
    if (!logOut_) return false;
    if (logWrote_ && logLineOpen_) logOut_->push_back('\n');
    logOut_ = nullptr;
    if (logTarget_ == LogTarget::String) return true;
    const size_t size = logBuffer_.size();
    if (logTarget_ == LogTarget::File)
    {
        ct::FileStream file(logPath_, ct::FileStream::Append);
        return file.is_open() && file.write(logBuffer_.data(), size) == size;
    }
    if (logBuffer_.empty()) return true;
    if (logTarget_ == LogTarget::Clipboard)
    {
        backend_.setClipboardText(StringView(logBuffer_.data(), logBuffer_.size()));
        return true;
    }
    const bool written = fwrite(logBuffer_.data(), 1u, size, stdout) == size;
    return fflush(stdout) == 0 && written;
}

void Context::logRendered(StringView text, const Vec2& position, float logicalSize)
{
    const char* prefix = logPrefix_;
    const char* suffix = logSuffix_;
    logPrefix_ = logSuffix_ = "";
    if (text.empty() && !prefix[0]) return;
    ct::String& out = *logOut_;
    if (logLineOpen_ && position.y > logLineY_ + logicalSize * 0.5f)
    {
        out.push_back('\n');
        logLineOpen_ = false;
    }
    else if (logLineOpen_)
        out.push_back(' ');
    logLineY_ = position.y;
    const auto write = [&](StringView part)
    {
        for (StringView::size_type i = 0u; i < part.size(); ++i)
        {
            if (!logLineOpen_)
                for (int space = 0; space < logDepth_ * 4; ++space) out.push_back(' ');
            out.push_back(part[i]);
            logLineOpen_ = part[i] != '\n';
        }
    };
    write(prefix);
    write(text);
    write(suffix);
    logWrote_ = true;
}

// A line of its own.
void Context::logRule()
{
    if (!logOut_ || !logOptions_.decorations) return;
    if (logLineOpen_) logOut_->push_back('\n');
    for (int space = 0; space < logDepth_ * 4; ++space) logOut_->push_back(' ');
    logOut_->append("---\n");
    logLineOpen_ = false;
    logWrote_ = true;
}

void Context::drawDragDropPreview()
{
    if (!dragDrop_.active || dragDrop_.preview.empty() || dragPreviewCustom_ ||
            (dragDrop_.flags & DragDropFlags::NoPreview) != 0u)
        return;
    const Rect viewport(0.0f, 0.0f, frame_.displaySize.x, frame_.displaySize.y);
    const TextMetrics metrics = measureText(theme_.font, dragDrop_.preview, scaledFontSize());
    const float padding = theme_.tooltipPadX;
    const float width = metrics.width + padding * 2.0f;
    const float height = metrics.height + theme_.tooltipPadY * 2.0f;
    const Vec2 place = tooltipPlace(width, height);
    const Rect preview(place.x, place.y, width, height);
    dragDropDrawList_.addRectFilled(preview, theme_.tooltipBg, viewport);
    dragDropDrawList_.addRect(preview, theme_.dialogBtnPrimary, viewport);
    drawText(dragDropDrawList_, theme_.font, dragDrop_.preview,
            Vec2(preview.x + padding, preview.y + theme_.tooltipPadY), scaledFontSize(),
            theme_.tooltipText, viewport);
}

void Context::drawToasts()
{
    struct ToastStack
    {
        float offset = 0.0f;
    };
    ToastStack stacks[9];
    const Rect viewport(0.0f, 0.0f, frame_.displaySize.x, frame_.displaySize.y);
    const float padding = theme_.tooltipPadX;
    for (ct::Vector<ToastState>::size_type i = toasts_.size(); i > 0u; --i)
    {
        const ToastState& toast = toasts_[i - 1u];
        if (toast.remaining <= 0.0f) continue;
        const TextMetrics metrics = measureText(theme_.font, toast.text, scaledFontSize());
        const float width = metrics.width + padding * 2.0f + 4.0f;
        const float height = metrics.height + theme_.tooltipPadY * 2.0f;
        float x = padding;
        float y = padding;
        const uint8_t anchor = static_cast<uint8_t>(toast.position);
        const uint8_t horizontal = anchor % 3u;
        const uint8_t vertical = anchor / 3u;
        if (anchor >= 9u) continue;
        if (horizontal == 1u) x = (viewport.width - width) * 0.5f;
        else if (horizontal == 2u)
            x = viewport.width - width - padding;
        if (vertical == 1u) y = (viewport.height - height) * 0.5f;
        else if (vertical == 2u)
            y = viewport.height - height - padding;
        y += vertical == 2u ? -stacks[anchor].offset : stacks[anchor].offset;
        stacks[anchor].offset += height + 8.0f;
        const float fadeTime = toast.duration < 0.4f ? toast.duration * 0.5f : 0.2f;
        const float entering = clamp((toast.duration - toast.remaining) / fadeTime, 0.0f, 1.0f);
        const float leaving = clamp(toast.remaining / fadeTime, 0.0f, 1.0f);
        const float alpha = entering < leaving ? entering : leaving;
        const auto faded = [alpha](Color color)
        {
            color.a = static_cast<uint8_t>(color.a * alpha);
            return color;
        };
        const Rect bounds(x, y, width, height);
        toastDrawList_.addRectFilled(bounds, faded(theme_.tooltipBg), viewport);
        toastDrawList_.addRect(bounds, faded(theme_.tooltipBorder), viewport);
        toastDrawList_.addRectFilled(Rect(bounds.x, bounds.y, 4.0f, bounds.height),
                faded(theme_.dialogBtnPrimary), viewport);
        drawText(toastDrawList_, theme_.font, toast.text,
                Vec2(bounds.x + padding + 4.0f, bounds.y + theme_.tooltipPadY), scaledFontSize(),
                faded(theme_.tooltipText), viewport);
    }
}

void Context::beginLayout(const WindowState& window)
{
    const float titleHeight = window.showTitleBar ? scaledTitleBarHeight() : 0.0f;
    const float padding = window.useClientArea ? 0.0f : theme_.windowPadding;
    const Vec2 origin(window.bounds.x + padding, window.bounds.y + titleHeight + padding);
    layout_.origin = origin;
    layout_.cursor = origin;
    layout_.baseOriginX = origin.x;
    layout_.lastItem = Rect();
    layout_.hasLastItem = false;
    layout_.hasExtent = false;
    // Um beginGroup sem endGroup não sobrevive à janela/child onde foi aberto.
    groups_.clear();
    layout_.groupDepth = 0;
    // O mesmo para um beginCombo sem endCombo: o container seguinte não pode
    // herdar um cursor que está dentro de um popup (ver beginCombo/endCombo).
    comboContentOpen_ = false;
    comboItemsSubmitted_ = false;
    comboAdvanceHeader_ = false;
    // O mesmo para o beginMultiSelect sem endMultiSelect.
    multiSelect_.active = false;
    multiSelect_.selected = Span<bool>();
    layout_.lineTop = origin.y;
    layout_.lineHeight = 0.0f;
    if (window.autoResize || window.scrollsX) layout_.fitRight = origin.x;
}

void Context::advanceLayout(const Rect& item)
{
    layout_.lastItem = item;
    layout_.nextItemWidth = 0.0f;
    item_.bounds = item;
    if (!layout_.hasExtent)
    {
        layout_.contentExtent = Vec2(item.x + item.width, item.y + item.height);
        layout_.hasExtent = true;
    }
    else
    {
        const float right = item.x + item.width;
        const float bottom = item.y + item.height;
        if (right > layout_.contentExtent.x) layout_.contentExtent.x = right;
        if (bottom > layout_.contentExtent.y) layout_.contentExtent.y = bottom;
    }
    const float itemRight = item.x + item.width;
    const bool fills = fillEdgeSet_ && fabsf(itemRight - fillEdge_) <= 0.5f;
    fillEdgeSet_ = false;
    if (!fills && itemRight > layout_.fitRight) layout_.fitRight = itemRight;
    if (!groups_.empty() && groups_.back().active && groups_.back().nesting == layoutNesting())
    {
        GroupState& group = groups_.back();
        const float right = item.x + item.width;
        const float bottom = item.y + item.height;
        if (right > group.extent.x) group.extent.x = right;
        if (bottom > group.extent.y) group.extent.y = bottom;
    }
    layout_.hasLastItem = true;
    // A altura da linha é a do item mais alto dela (o sameLine copia o y do último).
    if (fabsf(item.y - layout_.lineTop) < 0.5f)
    {
        if (item.height > layout_.lineHeight) layout_.lineHeight = item.height;
    }
    else
    {
        layout_.lineTop = item.y;
        layout_.lineHeight = item.height;
    }
    layout_.cursor.x = layout_.origin.x;
    layout_.cursor.y = layout_.lineTop + layout_.lineHeight + theme_.itemSpacing;
}

float Context::autoButtonWidth(const TextMetrics& metrics) const
{
    const float width = metrics.width + theme_.windowPadding * 2.0f;
    return width > 64.0f ? width : 64.0f;
}

const WindowState* Context::currentWindow() const
{
    return windows_.get(currentWindow_);
}

WindowState* Context::getOrCreateWindow(WidgetId id, StringView title, const Rect& bounds)
{
    WindowHandle* existing = windowsById_.find(id);
    if (existing) return windows_.get(*existing);

    WindowState state;
    state.id = id;
    state.title = String(title.data(), title.size());
    const StringView key = idLabel(title);
    state.key = String(key.data(), key.size());
    state.bounds = bounds;
    state.zOrder = nextZOrder_++;
    // Uma janela nova está por cima de tudo: quem está debaixo do ponteiro mudou.
    invalidatePointerWindow();
    // A choice recorded by setWindowButtons before this window existed.
    uint8_t* mask = windowButtons_.find(id);
    if (mask)
    {
        state.showMinimizeButton = (*mask & 1u) != 0;
        state.showMaximizeButton = (*mask & 2u) != 0;
    }
    const WindowHandle handle = windows_.emplace(state);
    windowsById_.put(id, handle);
    windowOrder_.push_back(handle);
    WindowState* created = windows_.get(handle);
    if (created)
    {
        created->drawList.shareGeometry(frameDrawList_);
        created->overlayDrawList.shareGeometry(frameDrawList_);
    }

    // A window the state file knows is created where it was left rather than
    // at the bounds the application asked for.
    WindowGeometry saved;
    saved.x = bounds.x;
    saved.y = bounds.y;
    saved.w = bounds.width;
    saved.h = bounds.height;
    // By the whole title is how files of before kept a "###id" window.
    if (created && (windowState_.getWindow(created->key, saved) ||
                           windowState_.getWindow(created->title, saved)))
        applyWindowGeometry(*created, saved);
    return created;
}

// ─────────────────────────────────────────────────────────────────────────────
//  Window state (.ini)
// ─────────────────────────────────────────────────────────────────────────────

Context::~Context()
{
    saveWindowState();
    delete debug_;
    delete idTool_;
    delete scopes_;
}

void Context::setWindowStatePath(const String& path)
{
    windowState_.setPath(path);
    if (!windowState_.path().empty()) loadWindowState();
}

void Context::windowGeometryOf(const WindowState& window, WindowGeometry& out)
{
    const Rect& source =
            window.maximized && window.hasRestoreBounds ? window.restoreBounds : window.bounds;
    out.x = source.x;
    out.y = source.y;
    out.w = source.width;
    out.h = source.height;
    out.minimized = window.minimized;
    out.maximized = window.maximized;
}

void Context::applyWindowGeometry(WindowState& window, const WindowGeometry& geometry)
{
    window.bounds = Rect(geometry.x, geometry.y, geometry.w, geometry.h);
    window.restoreBounds = window.bounds;
    // Only a maximized window needs the bounds it should return to; a normal
    // one has no restore state at all.
    window.hasRestoreBounds = geometry.maximized;
    window.minimized = geometry.minimized;
    window.maximized = geometry.maximized;
    window.loadedFromState = true;

    // The file was written on whatever screen the application had then: a window
    // it puts outside the one used now could never be grabbed again (there is no
    // public way to move it), so it is fitted as soon as the viewport is known.
    if (frame_.displaySize.x > 0.0f && frame_.displaySize.y > 0.0f) clampWindowToViewport(window);
    else
        window.clampToViewport = true;
}

void Context::clampWindowToViewport(WindowState& window)
{
    const float titleHeight = window.showTitleBar ? scaledTitleBarHeight() : 0.0f;
    const float controlWidth = scaledTitleBarHeight();
    const float controlsCount = 1.0f + (window.showMinimizeButton ? 1.0f : 0.0f) +
                                (window.showMaximizeButton ? 1.0f : 0.0f);
    const float controls = window.showWindowControls ? controlWidth * controlsCount : 0.0f;
    const float grip = 40.0f;
    const float minimumX = grip + controls - window.bounds.width;
    // The collapse arrow is not somewhere to drag from.
    const float arrow = window.collapsible && window.showTitleBar ? scaledTitleBarHeight() : 0.0f;
    const float maximumX = frame_.displaySize.x - grip - arrow;
    const float maximumY = frame_.displaySize.y - titleHeight;
    if (window.bounds.x > maximumX) window.bounds.x = maximumX;
    if (window.bounds.x < minimumX) window.bounds.x = minimumX;
    if (window.bounds.y > maximumY) window.bounds.y = maximumY;
    if (window.bounds.y < 0.0f) window.bounds.y = 0.0f;
}

bool Context::loadWindowState()
{
    const bool loaded = windowState_.load();
    for (WindowState& window: windows_.items())
    {
        if (!window.saveSettings) continue;
        WindowGeometry geometry;
        if (windowState_.getWindow(window.key, geometry) || windowState_.getWindow(window.title, geometry))
            applyWindowGeometry(window, geometry);
    }
    // Read again by the next beginChild that asks for it.
    for (auto& entry: childScrolls_) entry.value.loaded = false;
    return loaded;
}

bool Context::saveWindowState()
{
    for (const WindowState& window: windows_.items())
    {
        if (!window.saveSettings) continue;
        WindowGeometry geometry;
        windowGeometryOf(window, geometry);
        windowState_.putWindow(window.key, geometry);
    }
    // A dock space keeps the sizes its regions were dragged to and which panel
    // sits in which of them.
    for (auto& entry: dockSpaces_)
    {
        const DockSpaceState& space = entry.value;
        const String section = dockStateSection(space.name);
        windowState_.putNumber(section, "left_width", space.leftWidth);
        windowState_.putNumber(section, "right_width", space.rightWidth);
        windowState_.putNumber(section, "bottom_height", space.bottomHeight);
        captureDockArrangement(space);
    }
    for (auto& entry: childScrolls_)
    {
        const ChildScrollState& child = entry.value;
        if (!child.save || (child.size.x <= 0.0f && child.size.y <= 0.0f)) continue;
        const String section = childStateSection(entry.key);
        if (child.size.x > 0.0f) windowState_.putNumber(section, "size_w", child.size.x);
        if (child.size.y > 0.0f) windowState_.putNumber(section, "size_h", child.size.y);
    }
    return windowState_.save();
}

bool Context::removeWindow(StringView title)
{
    const WidgetId id = hashText(title);
    const WindowHandle* found = windowsById_.find(id);
    if (!found) return false;
    const WindowHandle removed = *found;
    windowsById_.erase(id);
    windowButtons_.erase(id);
    windowState_.removeWindow(title);
    windowState_.removeWindow(idLabel(title));
    for (ct::Vector<WindowHandle>::size_type i = 0u; i < windowOrder_.size(); ++i)
    {
        if (windowOrder_[i] == removed)
        {
            windowOrder_.erase(windowOrder_.begin() + i);
            break;
        }
    }
    windows_.erase(removed);
    if (currentWindow_ == removed) currentWindow_ = WindowHandle();
    if (focusedWindow_ == removed) focusedWindow_ = WindowHandle();
    if (draggingWindow_ == removed) draggingWindow_ = WindowHandle();
    if (resizingWindow_ == removed) resizingWindow_ = WindowHandle();
    invalidatePointerWindow();
    // modalWindowId_ and activeModal_ end by themselves on the next frame: the
    // window is not there to be submitted any more (releaseUnsubmittedBlockers).
    return true;
}

void Context::clearWidgetState()
{
    listScrolls_.clear();
    textScrolls_.clear();
    textTailLines_.clear();
    sequenceDrags_.clear();
    timeViews_.clear();
    numericEdits_.clear();
    colorPickers_.clear();
    childScrolls_.clear();
    virtualHeights_.clear();
    tabBars_.clear();
    tabBarDepth_ = 0;
    tabContentDepth_ = 0;
    splitterStates_.clear();
    gizmo2DStates_.clear();
    gizmo3DStates_.clear();
    wheelAreas_.clear();
    dockSpaces_.clear();
    tableResize_ = TableResizeState();
    tableScrolls_.clear();
    tableUserWidths_.clear();
    tableDefaultsApplied_.clear();
    numericEditId_ = InvalidWidgetId;
    numericEditText_.clear();
    numericEditValue_ = 0.0;
}

DockSlot Context::storedDockSlot(StringView spaceName, StringView title, DockSlot fallback) const
{
    const String section = dockStateSection(spaceName);
    if (section.empty()) return fallback;
    for (const DockSlotName& slotName: kDockSlotNames)
    {
        const String key = dockKey("tabs_", slotName.key);
        if (dockListHas(windowState_.get(section, key.c_str()), title)) return slotName.slot;
    }
    return fallback;
}

bool Context::storedDockTabOnTop(StringView spaceName, DockSlot slot, StringView title) const
{
    const String section = dockStateSection(spaceName);
    if (section.empty()) return false;
    for (const DockSlotName& slotName: kDockSlotNames)
    {
        if (slotName.slot != slot) continue;
        const String key = dockKey("selected_", slotName.key);
        return windowState_.get(section, key.c_str()) == String(title.data(), title.size());
    }
    return false;
}

void Context::captureDockArrangement(const DockSpaceState& space)
{
    const String section = dockStateSection(space.name);
    if (section.empty()) return;

    // Um título lembrado mas não desenhado é um painel fechado; desenhado noutra região, foi
    // arrastado.
    ct::Vector<String> drawn;
    for (const DockTabState& tab: space.tabs)
        if (dockTitleStorable(tab.key)) drawn.push_back(tab.key);

    for (const DockSlotName& slotName: kDockSlotNames)
    {
        const uint32_t slotIndex = dockSlotIndex(slotName.slot);
        const String tabsKey = dockKey("tabs_", slotName.key);
        const String selectedKey = dockKey("selected_", slotName.key);

        String tabs;
        String selected;
        for (const DockTabState& tab: space.tabs)
        {
            if (dockSlotIndex(tab.slot) != slotIndex || !dockTitleStorable(tab.key)) continue;
            dockAppendTitle(tabs, tab.key);
            if (tab.id == space.selected[slotIndex]) selected = tab.key;
        }

        const String remembered = windowState_.get(section, tabsKey.c_str());
        String::size_type start = 0;
        for (StringView title = dockListNext(remembered, start); !title.empty();
                title = dockListNext(remembered, start))
            if (!dockDrawnHas(drawn, title) && !dockListHas(tabs, title))
                dockAppendTitle(tabs, title);

        if (selected.empty())
        {
            const String rememberedSelected = windowState_.get(section, selectedKey.c_str());
            if (dockListHas(tabs, rememberedSelected)) selected = rememberedSelected;
        }

        windowState_.put(section, tabsKey.c_str(), tabs);
        windowState_.put(section, selectedKey.c_str(), selected);
    }
}

Rect Context::windowBounds(StringView title) const
{
    const WindowHandle* handle = windowsById_.find(hashText(title));
    if (!handle) return Rect();
    const WindowState* window = windows_.get(*handle);
    return window ? window->bounds : Rect();
}

Rect Context::contentRect(const Rect& local) const
{
    if (!currentWindow()) return Rect();
    return Rect(layout_.origin.x + local.x, layout_.origin.y + local.y, local.width, local.height);
}

Vec2 Context::toContentSpace(const Vec2& absolute) const
{
    if (!currentWindow()) return absolute;
    return Vec2(absolute.x - layout_.origin.x, absolute.y - layout_.origin.y);
}

Rect Context::contentClip() const
{
    if (tableActive_ && (table_->scrollY || table_->scrollX || table_->overflows) &&
            !(tooltipOpen_ && tooltipInTable_))
        return intersect(tableFrameClip(), tableRowClip());
    return tableFrameClip();
}

Rect Context::tableFrameClip() const
{
    const WindowState* window = currentWindow();
    if (!window) return Rect();
    const Rect viewport(0.0f, 0.0f, frame_.displaySize.x, frame_.displaySize.y);
    // O limite de partida: a janela, ou o ecrã para o corpo de um tooltip (é
    // desenhado por cima da janela, muitas vezes fora dela), ou o popup para o
    // conteúdo de um combo de conteúdo livre (o mesmo, com a caixa dele).
    // Only a child begun inside a tooltip cuts what is in the tooltip
    if (tooltipOpen_)
        return childStack_.size() > tooltipChildDepth_
                       ? intersect(childStack_.back().inTable ? childStack_.back().clip
                                                              : childStack_.back().content,
                                 viewport)
                       : viewport;
    Rect clip;
    if (comboContentOpen_) clip = comboContentClip_;
    else if (popupContentDepth_ > 0)
        clip = popupContentClip();
    else
    {
        clip = intersect(windowContentArea(*window), viewport);
        if (activeDockSpace_ != InvalidWidgetId)
        {
            const DockSpaceState* dockSpace = dockSpaces_.find(activeDockSpace_);
            if (dockSpace) clip = dockSpace->clip;
        }
    }
    // Um child dentro de um popup é cortado pelo popup E pela caixa do child.
    if (!childStack_.empty())
        clip = intersect(clip, childStack_.back().inTable ? childStack_.back().clip
                                                          : childStack_.back().content);
    if (!dockPanelStack_.empty()) clip = intersect(clip, dockPanelStack_.back().content);
    // O conteúdo de uma tab é cortado pela barra (a largura dela e o que sobra para
    // baixo).
    if (tabContentDepth_ > 0 && tabContent_[tabContentDepth_ - 1].active)
        clip = intersect(clip, tabContent_[tabContentDepth_ - 1].rect);
    // A table inside a cell stays within what cuts that cell (not for a popup opened in it).
    if (tableActive_ && table_->nested && table_->container == tableContainer())
        clip = intersect(clip, table_->outerClip);
    return clip;
}

void Context::trackDrag(uint32_t index)
{
    const float dx = pointer_.position.x - pointer_.pressedPosition[index].x;
    const float dy = pointer_.position.y - pointer_.pressedPosition[index].y;
    const float squared = dx * dx + dy * dy;
    if (squared > dragDistanceSquared_[index]) dragDistanceSquared_[index] = squared;
}

bool Context::navigationHere() const
{
    if (!navEnabled_ || (itemFlagBits_ & ItemFlags::NoNav) != 0u) return false;
    const WindowState* window = currentWindow();
    return !window || window->navigation || popupContentDepth_ > 0;
}

void Context::setNextInputTextFilter(InputTextCharFilter filter, void* user)
{
    nextCharFilter_ = filter;
    nextCharFilterUser_ = user;
}

void Context::hoverDisabled(const Rect& rect, const Rect& clip, WidgetId id)
{
    if (activeWidget_ != InvalidWidgetId || !contains(intersect(rect, clip), pointer_.position) ||
            pointerBlockedByOpenPopup(pointer_.position) || !currentWindowReceivesPointer())
        return;
    item_.hoveredDisabled = true;
    HoverClock& clock = disabledHover_;
    if (clock.frame == frameNumber_ && clock.id == id) return;
    const float x = pointer_.position.x - clock.position.x;
    const float y = pointer_.position.y - clock.position.y;
    const bool stayed = clock.id == id && clock.frame + 1u == frameNumber_;
    clock.seconds = stayed ? clock.seconds + frame_.deltaSeconds : 0.0f;
    clock.still = stayed && x * x + y * y <= 1.0f ? clock.still + frame_.deltaSeconds : 0.0f;
    if (clock.still == 0.0f) clock.position = pointer_.position;
    clock.id = id;
    clock.frame = frameNumber_;
}

bool Context::tooltipWanted() const
{
    return hotWidget_ == lastItemId_ ||
           (disabledTooltips_ && item_.hoveredDisabled && item_.id == lastItemId_);
}

bool Context::itemHovered(const Rect& rect, const Rect& clip, WidgetId id)
{
    if (debug_) debugSubmit(id, 1u);
    if (idTool_ && id == idTool_->target)
    {
        idToolCapture(id);
        idTool_->targetBounds = intersect(rect, clip);
    }
    lastItemId_ = id;
    if (nextHoverDelay_ >= 0.0f)
    {
        hoverDelayItem_ = id;
        itemHoverDelay_ = nextHoverDelay_;
        nextHoverDelay_ = -1.0f;
    }
    // Um item novo limpa o estado do anterior: o que é do item (hover, clique,
    // edição) é dele, e as consultas do item (isItemHovered e companhia) só
    // fazem sentido enquanto ele for o último. Os bounds e o id ficam já postos,
    // mesmo quando não há hover.
    item_.id = id;
    item_.bounds = rect;
    item_.clicked = false;
    item_.doubleClicked = false;
    item_.edited = false;
    item_.toggledOpen = false;
    item_.hoveredInRect = false;
    item_.hoveredInClip = false;
    item_.hoveredBlockedByActive = false;
    item_.hoveredBlockedByPopup = false;
    item_.hoveredDisabled = false;
    item_.focused = focusedWidget_ == id;
    item_.disabled = disabledDepth_ > 0u || tooltipOpen_;
    item_.flags = currentItemFlags();
    item_.active = activeWidget_ == id;
    item_.activated = item_.active && activeWidgetAtFrameStart_ != id;
    item_.deactivated = !item_.active && activeWidgetAtFrameStart_ == id;
    item_.deactivatedAfterEdit = item_.deactivated && activeWidgetEdited_;
    // Um tooltip fica debaixo do ponteiro: se as widgets lá dentro reagissem, o
    // hover saía à widget que o pediu e as duas piscavam.
    if (tooltipOpen_)
    {
        item_.hovered = false;
        item_.hoveredInRect = false;
        item_.hoveredInClip = false;
        item_.hoveredDelayed = false;
        item_.hoveredStationary = false;
        item_.hoveredBlockedByActive = false;
        item_.hoveredBlockedByPopup = false;
        return false;
    }
    // Num bloco desativado nada reage: sem hover não há hot, e é o hover que
    // quase todos os widgets usam para as cores de destaque.
    if (disabledDepth_ > 0u)
    {
        hoverDisabled(rect, clip, id);
        item_.hovered = false;
        item_.hoveredInRect = false;
        item_.hoveredInClip = false;
        item_.hoveredDelayed = false;
        item_.hoveredStationary = false;
        item_.hoveredBlockedByActive = false;
        item_.hoveredBlockedByPopup = false;
        return false;
    }
    // As condições do hover, uma a uma: o isItemHovered(flags) pode dispensar as
    // que um flag mandar dispensar (ver ItemHoverFlags).
    const bool blockedByActive = activeWidget_ != InvalidWidgetId && activeWidget_ != id;
    item_.hoveredBlockedByActive = blockedByActive;
    item_.hoveredBlockedByPopup = pointerBlockedByOpenPopup(pointer_.position);
    item_.hoveredInRect = contains(rect, pointer_.position);
    item_.hoveredInClip =
            !overlapCovered(id) && contains(intersect(rect, clip), pointer_.position);
    if (blockedByActive || item_.hoveredBlockedByPopup)
    {
        item_.hovered = false;
        item_.hoveredDelayed = false;
        item_.hoveredStationary = false;
        return false;
    }
    // O pointerOver() outra vez custava um segundo pointerBlockedByOpenPopup e um
    // segundo contains por item: as duas condições já estão medidas acima.
    const bool hovered =
            currentWindowReceivesPointer() && item_.hoveredInClip && !item_.hoveredBlockedByPopup;
    if (hovered) hotWidget_ = id;
    item_.hovered = hovered;
    // Dois relógios, como no ImGui: o Delay conta desde que o ponteiro entrou neste
    // item (mexer-se lá dentro não o reinicia), e o Stationary conta desde a última
    // vez que o ponteiro se mexeu (seja onde for).
    if (hovered && hoverDelayWidget_ != id)
    {
        hoverDelayWidget_ = id;
        hoverSeconds_ = 0.0f;
        hoverStationarySeconds_ = 0.0f;
        hoverStartPosition_ = pointer_.position;
    }
    else if (hovered)
    {
        hoverSeconds_ += frame_.deltaSeconds;
        const float deltaX = pointer_.position.x - hoverStartPosition_.x;
        const float deltaY = pointer_.position.y - hoverStartPosition_.y;
        if (deltaX * deltaX + deltaY * deltaY > 1.0f)
        {
            hoverStartPosition_ = pointer_.position;
            hoverStationarySeconds_ = 0.0f;
        }
        else
            hoverStationarySeconds_ += frame_.deltaSeconds;
    }
    if (hovered)
    {
        const float delay = id == hoverDelayItem_ ? itemHoverDelay_ : hoverDelay_;
        item_.hoveredDelayed = hoverSeconds_ >= delay;
        item_.hoveredStationary = hoverStationarySeconds_ >= delay;
    }
    else
    {
        item_.hoveredDelayed = false;
        item_.hoveredStationary = false;
    }
    return hovered;
}

void Context::setHoverDelay(float seconds)
{
    hoverDelay_ = seconds > 0.0f ? seconds : 0.0f;
}

void Context::setNextItemHoverDelay(float seconds)
{
    nextHoverDelay_ = seconds > 0.0f ? seconds : 0.0f;
}

float Context::tooltipDelayFor(WidgetId id) const
{
    if (hoverDelayItem_ != InvalidWidgetId &&
            (hoverDelayItem_ == id || hoverDelayItem_ == item_.id))
        return itemHoverDelay_;
    return tooltipDelay_;
}

void Context::setNextItemAllowOverlap()
{
    overlapNext_ = true;
}

bool Context::overlapCovered(WidgetId id)
{
    if (overlapNext_)
    {
        overlapNext_ = false;
        overlapId_ = id;
    }
    return id != InvalidWidgetId && id == overlapId_ && hotLastFrame_ != InvalidWidgetId &&
           hotLastFrame_ != id && activeWidget_ != id;
}

bool Context::itemClicked(const Rect& rect, const Rect& clip, WidgetId id, bool focusable)
{
    if (debug_) debugSubmit(id, 2u);
    // Pode ser o único teste do item (o invisibleButton): o estado dele é
    // limpo aqui também, não só no itemHovered.
    item_.id = id;
    item_.bounds = rect;
    item_.clicked = false;
    item_.edited = false;
    item_.toggledOpen = false;
    item_.focused = focusedWidget_ == id;
    item_.disabled = disabledDepth_ > 0u || tooltipOpen_;
    item_.flags = currentItemFlags();
    // Antes do registerFocusable: uma widget desativada também não entra na ordem
    // do foco.
    if (disabledDepth_ > 0u || tooltipOpen_) return false;
    if (focusable) registerFocusable(id, rect);
    if (activeWidget_ != InvalidWidgetId && activeWidget_ != id) return false;
    if (inputBlockedByModal()) return false;
    if (windowBlockedByModal()) return false;
    const uint32_t left = buttonIndex(PointerButton::Left);
    const Rect visible = overlapCovered(id) ? Rect() : intersect(rect, clip);
    // An item drawn over the one that allows it has to count as hovered, whatever it is.
    if (overlapId_ != InvalidWidgetId && id != overlapId_ && currentWindowReceivesPointer() &&
            !pointerBlockedByOpenPopup(pointer_.position) && contains(visible, pointer_.position))
        hotWidget_ = id;
    const bool doubleClicked = doubleClicked_[left];
    const bool pressedHere = pointerPressedIn(visible, left);
    if (pressedHere)
    {
        // Um widget novo a ficar ativo começa sem edições: o de antes já acabou.
        if (activeWidget_ != id) activeWidgetEdited_ = false;
        activeWidget_ = id;
        focusedWidget_ = id;
        if (debug_) debugNote(DebugEvent::Pressed, id);
    }

    const bool releasedHere =
            pointer_.released[left] && contains(visible, pointer_.releasedPosition[left]);
    const bool clicked = releasedHere && activeWidget_ == id;
    if (pointer_.released[left] && activeWidget_ == id) activeWidget_ = InvalidWidgetId;
    // O Enter sobre o item com foco também é um clique, para quem o perguntar.
    const bool asked = activatedItem_ == id;
    if (asked) activatedItem_ = InvalidWidgetId;
    const bool activated = clicked || asked || (focusedWidget_ == id && enterPressed_);
    if (debug_ && activated) debugNote(DebugEvent::Clicked, id);
    item_.clicked = activated;
    // On the press: the release is usually in a later frame, when it is no longer set.
    item_.doubleClicked = pressedHere && doubleClicked;
    item_.active = activeWidget_ == id;
    item_.activated = item_.active && activeWidgetAtFrameStart_ != id;
    item_.deactivated = !item_.active && activeWidgetAtFrameStart_ == id;
    item_.deactivatedAfterEdit = item_.deactivated && activeWidgetEdited_;
    item_.focused = focusedWidget_ == id;
    return activated;
}

bool Context::subItemHovered(const Rect& rect, const Rect& clip, WidgetId id)
{
    if (tooltipOpen_ || disabledDepth_ > 0u) return false;
    if (activeWidget_ != InvalidWidgetId && activeWidget_ != id) return false;
    if (pointerBlockedByOpenPopup(pointer_.position) || !currentWindowReceivesPointer() ||
            !contains(intersect(rect, clip), pointer_.position))
        return false;
    hotWidget_ = id;
    return true;
}

void Context::keepItemStatus(const ItemStatus& primary, const Rect& bounds)
{
    item_.id = primary.id;
    item_.bounds = bounds;
    item_.hovered = primary.hovered || item_.hovered;
    item_.active = primary.active || item_.active;
    item_.clicked = primary.clicked || item_.clicked;
    item_.doubleClicked = primary.doubleClicked || item_.doubleClicked;
    item_.edited = primary.edited || item_.edited;
    item_.focused = primary.focused || item_.focused;
    // As transições são do item principal: o sub-item que correu no meio (o campo
    // de texto de um slider, por exemplo) nunca esteve ativo, e sem isto apagava o
    // "ficou/ deixou de estar ativo" que a pista tinha acabado de dizer.
    item_.activated = primary.activated || item_.activated;
    item_.deactivated = primary.deactivated || item_.deactivated;
    item_.deactivatedAfterEdit = primary.deactivatedAfterEdit || item_.deactivatedAfterEdit;
    item_.disabled = primary.disabled;
    item_.flags = primary.flags;
}

void Context::setItemHoverRect(const Rect& bounds)
{
    item_.id = InvalidWidgetId;
    item_.bounds = bounds;
    item_.hovered =
            disabledDepth_ == 0u && !tooltipOpen_ && pointerOver(intersect(bounds, contentClip()));
    item_.clicked = false;
    item_.edited = false;
    item_.active = false;
    item_.focused = false;
    item_.disabled = disabledDepth_ > 0u || tooltipOpen_;
    item_.flags = currentItemFlags();
}

void Context::registerFocusable(WidgetId id, const Rect& rect)
{
    if (id == InvalidWidgetId || inputBlockedByModal() || outsideModalPopup() ||
            focusSeen_.contains(id))
        return;
    focusSeen_.insert(id);
    focusOrder_.push_back(id);
    focusWindows_.push_back(currentWindow_);
    // Out of navigation is also out of the Tab order.
    const WindowState* owner = currentWindow();
    const bool noNav = (itemFlagBits_ & ItemFlags::NoNav) != 0u;
    focusTabs_.push_back(noNav || (owner && !owner->navigation && popupContentDepth_ == 0) ? -1
                         : tabOrderStack_.empty() ? 0 : tabOrderStack_.back());
    if (focusNextItem_ && disabledDepth_ == 0u && !noNav)
    {
        focusNextItem_ = false;
        if (activateNextItem_) activatedItem_ = id;
        activateNextItem_ = false;
        focusedWidget_ = id;
        textInputWidget_ = InvalidWidgetId;
        navVisible_ = navigationHere();
    }
    if (!navigationHere() || disabledDepth_ > 0u) return;
    NavItem item;
    item.id = id;
    item.window = currentWindow_;
    item.rect = rect;
    item.clip = contentClip();
    item.drawList = currentDrawList();
    item.child = childStack_.empty() ? InvalidWidgetId : childStack_.back().id;
    const WindowState* window = currentWindow();
    item.view = !childStack_.empty() ? childStack_.back().content
                                     : (window ? windowContentArea(*window) : Rect());
    item.layer = comboContentOpen_ ? 1000 : popupContentIndex_ + 1;
    navItems_.push_back(item);
}

void Context::pushTabOrder(int order)
{
    tabOrderStack_.push_back(order);
}

void Context::popTabOrder()
{
    if (!tabOrderStack_.empty()) tabOrderStack_.pop_back();
}

void Context::focusNextWindow(int direction)
{
    if (direction == 0 || modalWindowId_ != InvalidWidgetId || activeModal_ != InvalidWidgetId) return;
    // The first, the last, and the ones around the focused window
    WindowHandle first, last, before, after;
    bool passed = false;
    for (ct::SlotMap<WindowState>::iterator it = windows_.begin(); it != windows_.end(); ++it)
    {
        const WindowHandle* handle = windowsById_.find(it->id);
        if (!handle) continue;
        if (*handle == focusedWindow_)
        {
            passed = true;
            continue;
        }
        if (!it->open || it->minimized || !it->inputs || !it->navigationFocus ||
                !windowSubmittedRecently(*it) ||
                *handle == mainMenuBarWindow_)
            continue;
        if (!first) first = *handle;
        last = *handle;
        if (!passed) before = *handle;
        else if (!after) after = *handle;
    }
    const WindowHandle target = direction > 0 ? (after ? after : first) : (before ? before : last);
    if (!target) return;
    focusWindow(target);
    focusedWidget_ = InvalidWidgetId;
    textInputWidget_ = InvalidWidgetId;
}

void Context::setKeyboardNavigation(bool enabled)
{
    navEnabled_ = enabled;
    if (!enabled) navVisible_ = false;
}

void Context::navScrollTo(const NavItem& item)
{
    float delta = 0.0f;
    if (item.rect.y < item.view.y) delta = item.rect.y - item.view.y;
    else if (item.rect.bottom() > item.view.bottom())
        delta = item.rect.bottom() - item.view.bottom();
    float across = 0.0f;
    if (item.rect.x < item.view.x || item.rect.width > item.view.width)
        across = item.rect.x - item.view.x;
    else if (item.rect.right() > item.view.right())
        across = item.rect.right() - item.view.right();
    if (delta == 0.0f && across == 0.0f) return;
    // Out of range is fine: the next begin clamps it, to 0 where nothing scrolls.
    if (item.child != InvalidWidgetId)
    {
        ChildScrollState* scroll = childScrolls_.find(item.child);
        if (!scroll) return;
        scroll->offset += delta;
        scroll->offsetX += across;
    }
    else if (WindowState* window = windows_.get(item.window))
    {
        window->scrollY += delta;
        window->scrollX += across;
    }
}

void Context::navigate()
{
    navMovedTo_ = InvalidWidgetId;
    // An owned arrow does not navigate, even when its owner has the focus.
    const auto arrow = [this](bool pressed, KeyCode key)
    { return int(pressed && keyOwner_[static_cast<uint32_t>(key)] == InvalidWidgetId); };
    const int x = arrow(rightPressed_, KeyCode::Right) - arrow(leftPressed_, KeyCode::Left);
    const int y = arrow(downPressed_, KeyCode::Down) - arrow(upPressed_, KeyCode::Up);
    if ((x == 0 && y == 0) || navKeysUsed_ || menuWasOpenAtFrameStart_ ||
            activeWidget_ != InvalidWidgetId || tabConsumedByWidget_)
        return;
    const NavItem* from = nullptr;
    int layer = 0;
    for (const NavItem& item: navItems_)
    {
        if (item.id == focusedWidget_) from = &item;
        if (item.window == focusedWindow_ && item.layer > layer) layer = item.layer;
    }
    if (from && (from->window != focusedWindow_ || from->layer != layer)) from = nullptr;

    const NavItem* best = nullptr;
    float bestScore = 0.0f;
    for (const NavItem& item: navItems_)
    {
        if (item.window != focusedWindow_ || item.layer != layer || &item == from) continue;
        if (!from)
        {
            best = &item;
            break;
        }
        const Rect& a = from->rect;
        const Rect& b = item.rect;
        // Distance along the arrow, and how far off its line (0 when they overlap).
        const float slack = 2.0f;
        const float along = y > 0 ? b.y - a.bottom()
                          : y < 0 ? a.y - b.bottom()
                          : x > 0 ? b.x - a.right()
                                  : a.x - b.right();
        if (along < -slack) continue;
        const float off = y != 0 ? larger(larger(b.x - a.right(), a.x - b.right()), 0.0f)
                                 : larger(larger(b.y - a.bottom(), a.y - b.bottom()), 0.0f);
        // Left and right stay on their row: another row is what up and down are for.
        if (y == 0 && off > 0.0f) continue;
        const float centre = y != 0 ? fabsf(b.x - a.x) : fabsf(b.y - a.y);
        const float score = larger(along, 0.0f) + off * 2.0f + centre * 0.01f;
        if (!best || score < bestScore)
        {
            best = &item;
            bestScore = score;
        }
    }
    navVisible_ = true;
    if (!best) return;
    focusedWidget_ = best->id;
    navMovedTo_ = best->id;
    navigationModifiers(navMovedControl_, navMovedShift_);
    textInputWidget_ = InvalidWidgetId;
    navScrollTo(*best);
}

void Context::drawNavRing()
{
    if (!navVisible_ || focusedWidget_ == InvalidWidgetId) return;
    for (const NavItem& item: navItems_)
    {
        if (item.id != focusedWidget_) continue;
        wantsKeyboard_ = true;
        if (item.drawList)
            item.drawList->addRect(Rect(item.rect.x - 1.0f, item.rect.y - 1.0f,
                                           item.rect.width + 2.0f, item.rect.height + 2.0f),
                    theme_.focusColor, item.clip, 2.0f);
        return;
    }
}

void Context::advanceFocus()
{
    // Um widget que usou o Tab para si (o editor de código) não perde o foco por ele.
    if (!tabPressed_ || focusOrder_.empty() || tabConsumedByWidget_ ||
            keyOwner_[static_cast<uint32_t>(KeyCode::Tab)] != InvalidWidgetId)
        return;

    using Index = ct::Vector<WidgetId>::size_type;
    WindowHandle window = focusedWindow_;
    for (Index i = 0u; i < focusOrder_.size(); ++i)
        if (focusOrder_[i] == focusedWidget_)
        {
            window = focusWindows_[i];
            break;
        }
    ct::Vector<Index> cycle;
    // The focused one is in it even when Tab skips it: the next is found from there
    bool ordered = false;
    for (Index i = 0u; i < focusOrder_.size(); ++i)
    {
        if (focusWindows_[i] != window || (focusTabs_[i] < 0 && focusOrder_[i] != focusedWidget_)) continue;
        if (focusTabs_[i] > 0) ordered = true;
        cycle.push_back(i);
    }
    if (cycle.empty()) return;
    if (ordered)
        ct::sort(cycle.begin(), cycle.end(), [this](Index a, Index b) {
            const int first = focusTabs_[a] > 0 ? focusTabs_[a] : 0;
            const int second = focusTabs_[b] > 0 ? focusTabs_[b] : 0;
            return first != second ? first < second : a < b;
        });

    Index selected = 0u;
    bool found = false;
    for (Index i = 0u; i < cycle.size(); ++i)
        if (focusOrder_[cycle[i]] == focusedWidget_)
        {
            selected = i;
            found = true;
            break;
        }
    if (tabShiftPressed_)
    {
        if (found) selected = selected == 0u ? cycle.size() - 1u : selected - 1u;
        else
            selected = cycle.size() - 1u;
    }
    else if (found)
    {
        selected = selected + 1u == cycle.size() ? 0u : selected + 1u;
    }
    focusedWidget_ = focusOrder_[cycle[selected]];
    textInputWidget_ = InvalidWidgetId;
    if (!navEnabled_) return;
    navVisible_ = true;
    for (const NavItem& item: navItems_)
        if (item.id == focusedWidget_)
        {
            navScrollTo(item);
            break;
        }
}

bool Context::sliderValue(const Rect& rect, const Rect& clip, WidgetId id, double& value,
        double minimum, double maximum, bool vertical, unsigned flags, bool integer,
        bool singlePrecision, float inset, const char* format)
{
    if (rect.width <= 0.0f || rect.height <= 0.0f) return false;
    // O item atualiza-se à mão: este caminho não passa pelo itemClicked (faz o
    // teste do ponteiro ele mesmo), e sem isto isItemActive/isItemClicked
    // ficavam com o que o item anterior tinha deixado.
    item_.id = id;
    item_.bounds = rect;
    item_.clicked = false;
    item_.edited = false;
    item_.focused = focusedWidget_ == id;
    item_.disabled = disabledDepth_ > 0u || tooltipOpen_;
    item_.flags = currentItemFlags();
    item_.active = activeWidget_ == id;
    item_.activated = item_.active && activeWidgetAtFrameStart_ != id;
    item_.deactivated = !item_.active && activeWidgetAtFrameStart_ == id;
    item_.deactivatedAfterEdit = item_.deactivated && activeWidgetEdited_;
    if (debug_) debugSubmit(id, 4u);
    registerFocusable(id, rect);
    if (disabledDepth_ > 0u || tooltipOpen_) return false;
    if (activeWidget_ != InvalidWidgetId && activeWidget_ != id) return false;

    const uint32_t left = buttonIndex(PointerButton::Left);
    const bool pressedHere =
            !overlapCovered(id) && pointerPressedIn(intersect(rect, clip), left);
    if (pressedHere)
    {
        if (activeWidget_ != id) activeWidgetEdited_ = false;
        activeWidget_ = id;
        focusedWidget_ = id;
        item_.active = true;
        item_.activated = activeWidgetAtFrameStart_ != id;
        item_.focused = true;
        if (debug_) debugNote(DebugEvent::Pressed, id);
    }

    bool changed = false;
    if (activeWidget_ == id && (pointer_.down[left] || pointer_.pressed[left]))
    {
        // Vertical: o valor cresce para cima, por isso o topo do rect é o máximo.
        const float along = vertical ? rect.y + rect.height - inset - pointer_.position.y
                                     : pointer_.position.x - rect.x - inset;
        const float travel = (vertical ? rect.height : rect.width) - inset * 2.0f;
        const double normalized = static_cast<double>(clamp(along / travel, 0.0f, 1.0f));
        const bool logarithmic =
                sliderLogarithmic(static_cast<float>(minimum), static_cast<float>(maximum), flags);
        double nextValue = minimum == maximum ? minimum
                                              : sliderValueFromNormDouble(normalized, minimum,
                                                        maximum, logarithmic);
        if ((flags & SliderFlags::WrapAround) != 0u)
            nextValue = wrapSliderValueDouble(nextValue, value,
                    minimum < maximum ? minimum : maximum, minimum < maximum ? maximum : minimum);
        if ((flags & SliderFlags::RoundToFormat) != 0u && !integer)
            nextValue = clampDouble(roundToFormat(nextValue, format),
                    minimum < maximum ? minimum : maximum, minimum < maximum ? maximum : minimum);
        // O valor que o chamador vai guardar: um ponteiro parado não é uma mudança.
        if (integer)
            nextValue = nextValue < 0.0 ? -floor(-nextValue + 0.5) : floor(nextValue + 0.5);
        else if (singlePrecision)
            nextValue = roundedToFloat(nextValue);
        changed = nextValue != value;
        value = nextValue;
    }
    else if (navigationHere() && hasKeyboardFocus(id) && minimum != maximum &&
             (vertical ? upPressed_ || downPressed_ : leftPressed_ || rightPressed_))
    {
        const double direction = (vertical ? upPressed_ : rightPressed_) ? 1.0 : -1.0;
        const double low = minimum < maximum ? minimum : maximum;
        const double high = minimum < maximum ? maximum : minimum;
        const bool logarithmic =
                sliderLogarithmic(static_cast<float>(minimum), static_cast<float>(maximum), flags);
        const double held = clampDouble(value, low, high);
        const double tweak = (flags & SliderFlags::SpeedTweaks) == 0u ? 1.0
                             : vertical ? keyStepTweak(KeyCode::Up, KeyCode::Down)
                                        : keyStepTweak(KeyCode::Left, KeyCode::Right);
        const double step = 0.01 * tweak;
        const double norm = clampDouble(sliderNormDouble(held, minimum, maximum, logarithmic) +
                                                direction * step, 0.0, 1.0);
        double nextValue = sliderValueFromNormDouble(norm, minimum, maximum, logarithmic);
        if (integer)
        {
            const double sign = minimum < maximum ? direction : -direction;
            nextValue = floor(nextValue + 0.5);
            // The slow step of an integer is one unit.
            if (nextValue == held || tweak < 1.0) nextValue = clampDouble(held + sign, low, high);
        }
        else if ((flags & SliderFlags::RoundToFormat) != 0u)
        {
            // A step smaller than the format shows would never move: take more of them.
            for (int steps = 1; steps <= 100; ++steps)
            {
                const double at = clampDouble(norm + direction * step * (steps - 1), 0.0, 1.0);
                nextValue = clampDouble(roundToFormat(sliderValueFromNormDouble(at, minimum,
                                                              maximum, logarithmic),
                                                format),
                        low, high);
                if (singlePrecision) nextValue = roundedToFloat(nextValue);
                if (nextValue != held) break;
            }
        }
        else if (singlePrecision)
            nextValue = roundedToFloat(nextValue);
        changed = nextValue != value;
        value = nextValue;
        navKeysUsed_ = true;
    }
    if (pointer_.released[left] && activeWidget_ == id)
    {
        // Como no itemClicked: largar dentro do widget é um clique.
        item_.clicked = contains(intersect(rect, clip), pointer_.releasedPosition[left]);
        if (debug_ && item_.clicked) debugNote(DebugEvent::Clicked, id);
        activeWidget_ = InvalidWidgetId;
    }
    item_.active = activeWidget_ == id;
    item_.deactivated = !item_.active && activeWidgetAtFrameStart_ == id;
    item_.deactivatedAfterEdit = item_.deactivated && activeWidgetEdited_;
    if (changed)
    {
        item_.edited = true;
        // Fica marcado para o isItemDeactivatedAfterEdit: o que foi editado enquanto
        // esteve ativo conta, mesmo que a edição seja de um frame anterior.
        if (activeWidget_ == id || item_.deactivated) activeWidgetEdited_ = true;
    }
    return changed;
}

// Where the cap of a fader sits along its travel, at a normalized value: the
// bottom for a vertical fader, the left for a horizontal one.
static float faderCapCentre(const Rect& rect, float capAlong, float travel, float norm,
        bool vertical)
{
    return vertical ? rect.y + rect.height - capAlong * 0.5f - travel * norm
                    : rect.x + capAlong * 0.5f + travel * norm;
}

// The lit top and the shaded bottom of a moulded cap. Cheaper than a gradient
// and enough to read as something with a thickness you can push.
static Color shade(const Color& color, float amount)
{
    float r = static_cast<float>(color.r) * amount;
    float g = static_cast<float>(color.g) * amount;
    float b = static_cast<float>(color.b) * amount;
    r = r > 255.0f ? 255.0f : r;
    g = g > 255.0f ? 255.0f : g;
    b = b > 255.0f ? 255.0f : b;
    return Color(static_cast<uint8_t>(r), static_cast<uint8_t>(g), static_cast<uint8_t>(b),
            color.a);
}

FaderStyle FaderStyle::accent(const Color& color)
{
    FaderStyle style;
    style.fill = color;
    style.hasFill = true;
    return style;
}

bool Context::fader(StringView idText, float& value, float minimum, float maximum,
        const Rect& bounds, FaderOrientation orientation, const FaderStyle& style)
{
    WindowState* window = currentWindow();
    if (!window || maximum <= minimum) return false;

    const Rect rect = contentRect(bounds);
    const Rect clip = contentClip();
    DrawList* drawList = currentDrawList();
    if (!drawList || rect.width <= 0.0f || rect.height <= 0.0f) return false;

    const WidgetId id = combineIds(makeWidgetId(idText), 0x4641444552000001ull);
    registerFocusable(id, rect);

    const bool vertical = orientation == FaderOrientation::Vertical;
    const float span = maximum - minimum;
    float norm = clamp((value - minimum) / span, 0.0f, 1.0f);

    // The groove runs the length of the control. The cap is the thicker piece
    // in the middle that a finger pushes, and travels the groove minus its own
    // thickness so it never hangs off either end.
    const float grooveThickness = clamp((vertical ? rect.width : rect.height) * 0.24f, 6.0f, 12.0f);
    const float capAlong = 14.0f;
    const float capAcross = clamp(vertical ? rect.width : rect.height, capAlong + 6.0f, 30.0f);
    float travel = (vertical ? rect.height : rect.width) - capAlong;
    if (travel < 1.0f) travel = 1.0f;

    // The press is taken over the whole control, which is what makes it usable
    // with a finger - but a press that lands on the cap keeps the gap it landed
    // with, so the cap does not jump under the hand.
    const uint32_t left = buttonIndex(PointerButton::Left);
    const Vec2 pointer = pointer_.position;
    float capCentre = faderCapCentre(rect, capAlong, travel, norm, vertical);
    if (pointerPressedIn(rect, left))
    {
        activeWidget_ = id;
        focusedWidget_ = id;
        const Rect cap =
                vertical ? Rect(rect.x + (rect.width - capAcross) * 0.5f,
                                   capCentre - capAlong * 0.5f, capAcross, capAlong)
                         : Rect(capCentre - capAlong * 0.5f,
                                   rect.y + (rect.height - capAcross) * 0.5f, capAlong, capAcross);
        faderGrabOffset_ = cap.contains(pointer.x, pointer.y)
                                   ? capCentre - (vertical ? pointer.y : pointer.x)
                                   : 0.0f;
    }

    bool changed = false;
    if (activeWidget_ == id && (pointer_.down[left] || pointer_.pressed[left]))
    {
        const float along = (vertical ? pointer.y : pointer.x) + faderGrabOffset_;
        const float from = vertical ? (rect.y + rect.height - capAlong * 0.5f - along) / travel
                                    : (along - rect.x - capAlong * 0.5f) / travel;
        norm = clamp(from, 0.0f, 1.0f);
        const float nextValue = minimum + span * norm;
        changed = nextValue != value;
        value = nextValue;
        capCentre = faderCapCentre(rect, capAlong, travel, norm, vertical);
    }
    if (pointer_.released[left] && activeWidget_ == id) activeWidget_ = InvalidWidgetId;

    const bool hovered = itemHovered(rect, clip, id);
    const Color accent = style.hasFill ? style.fill : theme_.focusColor;
    const Color grooveColour = style.hasGroove ? style.groove : theme_.sliderBackground;
    const Color capColour =
            style.hasCap ? style.cap : (hovered ? theme_.buttonHovered : theme_.buttonBackground);
    const Color capLine = style.hasCapLine ? style.capLine : accent;

    const Rect groove = vertical ? Rect(rect.x + (rect.width - grooveThickness) * 0.5f, rect.y,
                                           grooveThickness, rect.height)
                                 : Rect(rect.x, rect.y + (rect.height - grooveThickness) * 0.5f,
                                           rect.width, grooveThickness);
    const float grooveRadius = grooveThickness * 0.5f;
    drawList->addRectFilledRounded(groove, grooveRadius, grooveColour, clip);

    // The value reads as the filled part of the groove, in the accent colour.
    if (vertical)
        drawList->addRectFilledRounded(
                Rect(groove.x, capCentre, groove.width, rect.y + rect.height - capCentre),
                grooveRadius, accent, clip);
    else
        drawList->addRectFilledRounded(
                Rect(groove.x, groove.y, capCentre - groove.x, groove.height), grooveRadius, accent,
                clip);

    // Marks down the side of the groove, wherever the control is wide enough to
    // hold them without reaching into a neighbour.
    const float margin = ((vertical ? rect.width : rect.height) - grooveThickness) * 0.5f;
    if (style.ticks && margin >= 8.0f && travel >= 48.0f)
    {
        const float tickLength = margin - 4.0f < 8.0f ? margin - 4.0f : 8.0f;
        const float tickStart = vertical ? groove.right() + 3.0f : groove.bottom() + 3.0f;
        for (int i = 0; i <= 10; ++i)
        {
            const float along =
                    faderCapCentre(rect, capAlong, travel, static_cast<float>(i) / 10.0f, vertical);
            const float length = (i % 5 == 0) ? tickLength : tickLength * 0.6f;
            if (vertical)
                drawList->addLine(Vec2(tickStart, along), Vec2(tickStart + length, along),
                        theme_.borderColor, clip, 1.0f);
            else
                drawList->addLine(Vec2(along, tickStart), Vec2(along, tickStart + length),
                        theme_.borderColor, clip, 1.0f);
        }
    }

    const Rect cap =
            vertical ? Rect(rect.x + (rect.width - capAcross) * 0.5f, capCentre - capAlong * 0.5f,
                               capAcross, capAlong)
                     : Rect(capCentre - capAlong * 0.5f, rect.y + (rect.height - capAcross) * 0.5f,
                               capAlong, capAcross);
    drawList->addRectFilledRounded(cap, 3.0f, capColour, clip);
    drawList->addRectFilled(vertical ? Rect(cap.x + 2.0f, cap.y, cap.width - 4.0f, 1.0f)
                                     : Rect(cap.x, cap.y + 2.0f, 1.0f, cap.height - 4.0f),
            shade(capColour, 1.6f), clip);
    drawList->addRectFilled(
            vertical ? Rect(cap.x + 2.0f, cap.bottom() - 1.0f, cap.width - 4.0f, 1.0f)
                     : Rect(cap.right() - 1.0f, cap.y + 2.0f, 1.0f, cap.height - 4.0f),
            shade(capColour, 0.55f), clip);
    // The line across the cap is what the eye lines up with the marks.
    drawList->addRectFilled(vertical
                                    ? Rect(cap.x + 3.0f, capCentre - 1.0f, cap.width - 6.0f, 2.0f)
                                    : Rect(capCentre - 1.0f, cap.y + 3.0f, 2.0f, cap.height - 6.0f),
            capLine, clip);
    if (changed) item_.edited = true;
    return changed;
}

void Context::drawWindow(WindowState& window)
{
    if (window.maximized) window.bounds = workArea();
    const Rect viewport(0.0f, 0.0f, frame_.displaySize.x, frame_.displaySize.y);
    const float titleHeight = window.showTitleBar ? scaledTitleBarHeight() : 0.0f;
    const float controlWidth = scaledTitleBarHeight();
    const bool showClose = window.showWindowControls && window.closable;
    const bool showMinimize = window.showWindowControls && window.showMinimizeButton;
    const bool showMaximize = window.showWindowControls && window.showMaximizeButton;
    const float controlsCount =
            (showClose ? 1.0f : 0.0f) + (showMinimize ? 1.0f : 0.0f) + (showMaximize ? 1.0f : 0.0f);
    const float controlsWidth = window.showWindowControls ? controlWidth * controlsCount : 0.0f;
    const Rect closeButton(window.bounds.x + window.bounds.width - controlWidth, window.bounds.y,
            controlWidth, titleHeight);
    float controlsX = showClose ? closeButton.x : window.bounds.x + window.bounds.width;
    Rect minimizeButton;
    Rect maximizeButton;
    if (showMinimize)
    {
        controlsX -= controlWidth;
        minimizeButton = Rect(controlsX, window.bounds.y, controlWidth, titleHeight);
    }
    if (showMaximize)
    {
        controlsX -= controlWidth;
        maximizeButton = Rect(controlsX, window.bounds.y, controlWidth, titleHeight);
    }
    const WidgetId maximizeId = combineIds(window.id, 0x4d415849);
    if (showMaximize && itemClicked(maximizeButton, viewport, maximizeId, false))
    {
        if (window.maximized) restoreWindow(window.title);
        else
            maximizeWindow(window.title);
    }
    const bool showArrow = window.collapsible && window.showTitleBar;
    const float arrowWidth = showArrow ? controlWidth : 0.0f;
    const WidgetId arrowId = combineIds(window.id, 0x434f4c4c41505345ull);
    const Rect arrowButton(window.bounds.x, window.bounds.y, arrowWidth, titleHeight);
    const bool arrowHovered = showArrow && itemHovered(arrowButton, viewport, arrowId);
    if (showArrow && itemClicked(arrowButton, viewport, arrowId, false))
    {
        window.minimized = !window.minimized;
        // Or Enter would toggle it again.
        focusedWidget_ = InvalidWidgetId;
        invalidatePointerWindow();
    }
    const Rect dragArea(window.bounds.x + arrowWidth, window.bounds.y,
            window.bounds.width > controlsWidth + arrowWidth
                    ? window.bounds.width - controlsWidth - arrowWidth
                    : 0.0f,
            titleHeight);
    const float resizeGripSize = 12.0f;
    const Rect resizeGrip(window.bounds.x + window.bounds.width - resizeGripSize,
            window.bounds.y + window.bounds.height - resizeGripSize, resizeGripSize,
            resizeGripSize);
    const WidgetId closeId = combineIds(window.id, 0x434c4f5345ull);
    const WidgetId minimizeId = combineIds(window.id, 0x4d494e494d495a45ull);
    const WidgetId dragId = combineIds(window.id, 0x44524147ull);
    const WidgetId resizeId = combineIds(window.id, 0x524553495a45ull);
    const bool closeHovered = showClose && itemHovered(closeButton, viewport, closeId);
    const bool minimizeHovered = showMinimize && itemHovered(minimizeButton, viewport, minimizeId);

    if (showClose && itemClicked(closeButton, viewport, closeId, false))
    {
        window.open = false;
        window.minimized = false;
        draggingWindow_ = WindowHandle();
        resizingWindow_ = WindowHandle();
        focusedWidget_ = InvalidWidgetId;
        textInputWidget_ = InvalidWidgetId;
        openCombo_ = InvalidWidgetId;
        return;
    }
    if (showMinimize && itemClicked(minimizeButton, viewport, minimizeId, false))
        window.minimized = !window.minimized;

    const uint32_t left = buttonIndex(PointerButton::Left);
    const bool toggledByDoubleClick = showArrow && doubleClicked_[left] &&
                                      pointerPressedIn(intersect(dragArea, viewport), left) &&
                                      activeWidget_ == InvalidWidgetId;
    if (toggledByDoubleClick)
    {
        window.minimized = !window.minimized;
        invalidatePointerWindow();
    }
    const bool pressedResize = window.allowResize && !window.maximized && !window.minimized &&
                               pointerPressedIn(intersect(resizeGrip, viewport), left) &&
                               activeWidget_ == InvalidWidgetId;
    if (pressedResize)
    {
        activeWidget_ = resizeId;
        resizingWindow_ = currentWindow_;
    }
    if (resizingWindow_ == currentWindow_ && activeWidget_ == resizeId)
    {
        if (pointer_.down[left] || pointer_.pressed[left] || pointer_.released[left])
        {
            const float minimumWidth = titleHeight * 4.0f;
            const float minimumHeight =
                    titleHeight + theme_.windowPadding * 2.0f + scaledWidgetHeight();
            const float width = pointer_.position.x - window.bounds.x;
            const float height = pointer_.position.y - window.bounds.y;
            window.bounds.width = width > minimumWidth ? width : minimumWidth;
            window.bounds.height = height > minimumHeight ? height : minimumHeight;
            limitWindowSize(window);
            invalidatePointerWindow();
        }
        if (pointer_.released[left])
        {
            activeWidget_ = InvalidWidgetId;
            resizingWindow_ = WindowHandle();
        }
    }
    const bool pressedTitle = !toggledByDoubleClick && window.allowMove && !window.maximized &&
                              pointerPressedIn(intersect(dragArea, viewport), left) &&
                              activeWidget_ == InvalidWidgetId;
    if (pressedTitle)
    {
        activeWidget_ = dragId;
        draggingWindow_ = currentWindow_;
        windowDragOffset_ = Vec2(pointer_.pressedPosition[left].x - window.bounds.x,
                pointer_.pressedPosition[left].y - window.bounds.y);
    }
    if (draggingWindow_ == currentWindow_ && activeWidget_ == dragId)
    {
        if (pointer_.down[left] || pointer_.pressed[left])
        {
            window.bounds.x = pointer_.position.x - windowDragOffset_.x;
            window.bounds.y = pointer_.position.y - windowDragOffset_.y;
            invalidatePointerWindow();
            // Com o botão premido o ponteiro pode sair do ecrã: a barra de título não pode ir
            // atrás.
            clampWindowToViewport(window);
        }
        if (pointer_.released[left])
        {
            activeWidget_ = InvalidWidgetId;
            draggingWindow_ = WindowHandle();
        }
    }

    const Rect resolvedTitleBar(window.bounds.x, window.bounds.y, window.bounds.width, titleHeight);
    if (!window.minimized && window.backgroundAlpha > 0.0f)
    {
        Color background = theme_.windowBackground;
        if (window.backgroundAlpha < 1.0f)
            background.a = static_cast<uint8_t>(background.a * window.backgroundAlpha + 0.5f);
        window.drawList.addRectFilled(window.bounds, background, viewport);
    }
    if (window.showTitleBar)
        window.drawList.addRectFilled(resolvedTitleBar, theme_.titleBarBackground, viewport);
    const Rect resolvedCloseButton(window.bounds.x + window.bounds.width - controlWidth,
            window.bounds.y, controlWidth, titleHeight);
    float resolvedControlsX =
            showClose ? resolvedCloseButton.x : window.bounds.x + window.bounds.width;
    Rect resolvedMinimizeButton;
    Rect resolvedMaximizeButton;
    if (showMinimize)
    {
        resolvedControlsX -= controlWidth;
        resolvedMinimizeButton =
                Rect(resolvedControlsX, window.bounds.y, controlWidth, titleHeight);
    }
    if (showMaximize)
    {
        resolvedControlsX -= controlWidth;
        resolvedMaximizeButton =
                Rect(resolvedControlsX, window.bounds.y, controlWidth, titleHeight);
    }
    if (showMinimize && minimizeHovered)
        window.drawList.addRectFilled(resolvedMinimizeButton, theme_.buttonHovered, viewport);
    if (showClose && closeHovered)
        window.drawList.addRectFilled(resolvedCloseButton, theme_.buttonHovered, viewport);
    if (window.showTitleBar)
    {
        const StringView title = visibleLabel(window.title);
        const TextMetrics metrics = measureText(theme_.font, title, scaledFontSize());
        const Vec2 titlePosition(window.bounds.x + arrowWidth + theme_.windowPadding,
                window.bounds.y + (titleHeight - metrics.height) * 0.5f);
        drawText(window.drawList, theme_.font, title, titlePosition, scaledFontSize(),
                theme_.labelText, viewport);
    }
    if (showArrow)
    {
        const Rect arrow(window.bounds.x, window.bounds.y, arrowWidth, titleHeight);
        if (arrowHovered) window.drawList.addRectFilled(arrow, theme_.buttonHovered, viewport);
        drawArrowGlyph(window.drawList, arrow,
                window.minimized ? ArrowDirection::Right : ArrowDirection::Down,
                theme_.labelText, viewport);
    }
    if (window.showWindowControls)
    {
        if (showMaximize)
        {
            const Rect maximizeGlyph(resolvedMaximizeButton.x + 8.0f,
                    resolvedMaximizeButton.y + 8.0f, controlWidth - 16, titleHeight - 16);
            window.drawList.addRect(maximizeGlyph, theme_.labelText, viewport);
            if (window.maximized)
                window.drawList.addRect(Rect(maximizeGlyph.x + 3, maximizeGlyph.y - 3,
                                                maximizeGlyph.width, maximizeGlyph.height),
                        theme_.labelText, viewport);
        }
        const TextMetrics closeMetrics = measureText(theme_.font, StringView("x"), scaledFontSize());
        if (showMinimize)
        {
            const TextMetrics minimizeMetrics =
                    measureText(theme_.font, StringView("-"), scaledFontSize());
            drawText(window.drawList, theme_.font, StringView("-"),
                    Vec2(resolvedMinimizeButton.x + (controlWidth - minimizeMetrics.width) * 0.5f,
                            resolvedMinimizeButton.y +
                                    (titleHeight - minimizeMetrics.height) * 0.5f),
                    scaledFontSize(), theme_.labelText, viewport);
        }
        if (showClose)
            drawText(window.drawList, theme_.font, StringView("x"),
                    Vec2(resolvedCloseButton.x + (controlWidth - closeMetrics.width) * 0.5f,
                            resolvedCloseButton.y + (titleHeight - closeMetrics.height) * 0.5f),
                    scaledFontSize(), theme_.labelText, viewport);
    }
}

WindowHandle Context::topWindowAt(const Vec2& position) const
{
    WindowHandle result;
    uint64_t highestZ = 0;
    for (ct::Vector<WindowHandle>::size_type i = 0; i < windowOrder_.size(); ++i)
    {
        const WindowState* window = windows_.get(windowOrder_[i]);
        const Rect hitBounds(window ? window->bounds.x : 0.0f, window ? window->bounds.y : 0.0f,
                window ? window->bounds.width : 0.0f,
                window && window->minimized ? scaledTitleBarHeight()
                                            : (window ? window->bounds.height : 0.0f));
        if (window && window->open && window->inputs && windowSubmittedRecently(*window) &&
                contains(hitBounds, position) && window->zOrder >= highestZ)
        {
            highestZ = window->zOrder;
            result = windowOrder_[i];
        }
    }
    return result;
}

WindowHandle Context::windowAtPointer() const
{
    if (pointerWindowValid_ && pointerWindowFrame_ == frameNumber_) return pointerWindow_;
    pointerWindow_ = topWindowAt(pointer_.position);
    pointerWindowFrame_ = frameNumber_;
    pointerWindowValid_ = true;
    return pointerWindow_;
}

void Context::focusWindow(WindowHandle handle)
{
    if (!handle) return;
    for (ct::SlotMap<WindowState>::iterator it = windows_.begin(); it != windows_.end(); ++it)
        it->focused = false;
    WindowState* window = windows_.get(handle);
    if (!window) return;
    window->focused = true;
    if (window->raiseOnFocus) window->zOrder = nextZOrder_++;
    focusedWindow_ = handle;
    invalidatePointerWindow();
}

bool Context::currentWindowReceivesPointer() const
{
    if (activeModal_ != InvalidWidgetId || windowBlockedByModal()) return false;
    if (!currentWindow_) return false;
    if (currentWindow_ == windowAtPointer()) return true;
    return pointerInsideOwnPopup(pointer_.position);
}

bool Context::windowBlockedByModal() const
{
    if (modalWindowId_ == InvalidWidgetId) return false;
    const WindowState* window = currentWindow();
    return !window || window->id != modalWindowId_;
}

// A menu bar dropdown/context menu is drawn into its window's overlay list
// (endMenu), not a window of its own - topWindowAt() never sees it, so
// currentWindowReceivesPointer() alone lets whatever sits underneath the
// popup keep hovering/clicking through it (a symbol tree row, a tab, ...).
// While a menu is open, any point outside its popup rect (and any open
// submenu's) is blocked here; itemHovered/itemClicked call this so every
// widget gets the guard for free. The menu's own items are unaffected:
// their rects live inside menuPopupBounds_ and subMenus_ by
// construction, so they never hit this early return - this used to also
// short-circuit on activeMenu_ != InvalidWidgetId ("submitting the open
// menu's own items right now"), but activeMenu_ is only set once
// beginContextMenu/beginMenu itself has run this frame; a widget submitted
// BEFORE that call in the same frame (e.g. Editor.cpp's codeEditor(), drawn
// ahead of its own beginContextMenu) saw activeMenu_ still
// InvalidWidgetId and slipped through unblocked even while sitting right
// under the popup, stealing activeWidget_ out from under the menu item the
// pointer was actually over. The bounds check below already covers the
// menu's own items on its own, so the shortcut added nothing but this gap.
//
// Uses the frame-start snapshot (menuWasOpenAtFrameStart_/
// menuPopupBoundsAtFrameStart_ and subMenus_), not the
// live openMenu_/menuPopupBounds_: beginMenu's "clicked outside the menu"
// branch clears openMenu_ the instant that click is processed, which runs
// well before later widgets (a symbol tree, further down the same frame)
// get to see the same click via itemClicked - reading openMenu_ live would
// have already forgotten the menu was open when that exact click landed,
// so the click would fall through to whatever is underneath it instead of
// being consumed by closing the menu.
//
// An open comboBox list is a popup of the same kind and gets the same rule:
// only its header and its list stay live; a press anywhere else closes it
// (comboBox) and is consumed by that.
bool Context::pointerBlockedByOpenPopup(const Vec2& point) const
{
    // Dentro de um popup aberto só passam os itens que o popup está a submeter
    // neste momento. Perguntar apenas "o ponto está na área do popup?" deixava o
    // que está por baixo receber o ponteiro, porque o rect de um widget de
    // conteúdo também cai dentro dessa área: com um dropdown aberto sobre um
    // botão da janela, era o botão a ficar hot debaixo do menu. Quem submete
    // itens de popup é o beginMenu/beginSubMenu/beginContextMenu (activeMenu_) e
    // a lista de um combo aberto (comboItemsSubmitted_).
    const bool insideComboPopup =
            comboWasOpenAtFrameStart_ && contains(comboPopupBoundsAtFrameStart_, point);
    const bool insideMenuPopup =
            menuWasOpenAtFrameStart_ && (contains(menuPopupBoundsAtFrameStart_, point) ||
                                                insideSubMenus(point));
    // Os popups abertos (a pilha toda: um clique em qualquer um deles pertence-lhe).
    bool anyPopup = false;
    bool insidePopup = false;
    for (int i = 0; i < popupDepth_; ++i)
    {
        if (!popups_[i].wasOpenAtFrameStart) continue;
        anyPopup = true;
        if (contains(popups_[i].boundsAtFrameStart, point)) insidePopup = true;
    }
    if (dockTabListWasOpenAtFrameStart_ && contains(dockTabListBoundsAtFrameStart_, point))
        return !dockTabListItemsSubmitted_;
    if (insideComboPopup || insideMenuPopup || insidePopup)
        return activeMenu_ == InvalidWidgetId && popupContentIndex_ < 0 && !comboItemsSubmitted_;
    if (anyPopup) return true;
    if (comboWasOpenAtFrameStart_ && !contains(comboBoundsAtFrameStart_, point)) return true;
    if (!menuWasOpenAtFrameStart_) return false;
    // The menu bar strip itself stays live while a dropdown is open - that's
    // what lets hovering "Edit" switch the open menu away from "File"
    // (beginMenu's own hover-to-switch branch) and a click on another
    // top-level entry work in the same frame it closes this one.
    if (contains(menuBarBounds_, point)) return false;
    return true;
}

bool Context::inputBlockedByModal() const
{
    return activeModal_ != InvalidWidgetId || windowBlockedByModal();
}

bool Context::itemPressedIn(const Rect& visible, uint32_t button) const
{
    return disabledDepth_ == 0u && !tooltipOpen_ && pointerPressedIn(visible, button);
}

bool Context::pointerPressedIn(const Rect& visible, uint32_t button) const
{
    if (!pointer_.pressed[button] || inputBlockedByModal()) return false;
    const Vec2& position = pointer_.pressedPosition[button];
    // beginFrame focuses the window under a left press, so for the left
    // button "focused" means "on top at the press". Right/middle presses do
    // not change focus, so ask for the top window at the press directly.
    const bool ownWindow = (button == buttonIndex(PointerButton::Left)
                                           ? currentWindow_ == focusedWindow_
                                           : currentWindow_ != WindowHandle() &&
                                                     currentWindow_ == topWindowAt(position)) ||
                           pointerInsideOwnPopup(position);
    return ownWindow && contains(visible, position) && !pointerBlockedByOpenPopup(position);
}

Rect Context::popupClipRect() const
{
    return Rect(0.0f, 0.0f, frame_.displaySize.x, frame_.displaySize.y);
}

bool Context::pointerInsideOwnPopup(const Vec2& point) const
{
    const WindowHandle owner = popupOwnerAt(point);
    return owner && owner == currentWindow_;
}

WindowHandle Context::popupOwnerAt(const Vec2& point) const
{
    for (int i = popupDepth_ - 1; i >= 0; --i)
        if (popups_[i].wasOpenAtFrameStart && windows_.get(popups_[i].window) &&
                contains(popups_[i].boundsAtFrameStart, point))
            return popups_[i].window;
    if (!windows_.get(popupWindow_)) return WindowHandle();
    if (comboWasOpenAtFrameStart_ && contains(comboPopupBoundsAtFrameStart_, point))
        return popupWindow_;
    if (menuWasOpenAtFrameStart_ && (contains(menuPopupBoundsAtFrameStart_, point) ||
                                            insideSubMenus(point)))
        return popupWindow_;
    return WindowHandle();
}

bool Context::movingTowardSubMenu(const Rect& parent, const Rect& child) const
{
    if (child.height <= 0.0f) return false;
    const float unit = scaledFontSize();
    const float direction = parent.x < child.x ? 1.0f : -1.0f;
    Vec2 a = pointer_.previousPosition;
    Vec2 b = direction > 0.0f ? Vec2(child.x, child.y) : Vec2(child.x + child.width, child.y);
    Vec2 c = direction > 0.0f ? Vec2(child.x, child.y + child.height)
                              : Vec2(child.x + child.width, child.y + child.height);
    const float slack = clamp(fabsf(a.x - b.x) * 0.30f, unit * 0.5f, unit * 2.5f);
    a.x += direction * -0.5f;
    b.x += direction * unit;
    c.x += direction * unit;
    const float up = (b.y - slack) - a.y;
    const float down = (c.y + slack) - a.y;
    b.y = a.y + (up > -unit * 8.0f ? up : -unit * 8.0f);
    c.y = a.y + (down < unit * 8.0f ? down : unit * 8.0f);
    const Vec2 p = pointer_.position;
    const bool b1 = ((p.x - b.x) * (a.y - b.y) - (p.y - b.y) * (a.x - b.x)) < 0.0f;
    const bool b2 = ((p.x - c.x) * (b.y - c.y) - (p.y - c.y) * (b.x - c.x)) < 0.0f;
    const bool b3 = ((p.x - a.x) * (c.y - a.y) - (p.y - a.y) * (c.x - a.x)) < 0.0f;
    return b1 == b2 && b2 == b3;
}

bool Context::ownWheelArea(WidgetId id, const Rect& area, uint32_t depth, bool canScroll)
{
    if (!canScroll) return false;
    const WindowState* window = currentWindow();
    const WidgetId windowId = window ? window->id : InvalidWidgetId;
    // The deepest area under the pointer wins; at the same depth the one
    // submitted last (the one drawn on top of the other). Areas are what each
    // scroll area was the previous frame, so this is decided before anything is
    // drawn and the wheel still moves something the frame it arrives.
    bool owned = true;
    if (contains(area, pointer_.position))
    {
        WidgetId bestId = InvalidWidgetId;
        uint32_t bestDepth = 0u;
        uint32_t bestOrder = 0u;
        bool haveBest = false;
        for (auto& entry: wheelAreas_)
        {
            const WheelArea& candidate = entry.value;
            if (candidate.frame + 1u != frameNumber_ || candidate.window != windowId ||
                    !contains(candidate.rect, pointer_.position))
                continue;
            if (!haveBest || candidate.depth > bestDepth ||
                    (candidate.depth == bestDepth && candidate.order > bestOrder))
            {
                haveBest = true;
                bestId = entry.key;
                bestDepth = candidate.depth;
                bestOrder = candidate.order;
            }
        }
        // No area the previous frame knew: the pointer just moved here, so this
        // one takes it rather than dropping the event on the floor.
        owned = !haveBest || bestId == id;
    }
    WheelArea record;
    record.rect = area;
    record.window = windowId;
    record.depth = depth;
    record.order = wheelOrderCounter_++;
    record.frame = frameNumber_;
    wheelAreas_.put(id, record);
    return owned;
}

bool Context::pointerOver(const Rect& visible) const
{
    return currentWindowReceivesPointer() && contains(visible, pointer_.position) &&
           !pointerBlockedByOpenPopup(pointer_.position);
}

bool Context::hasKeyboardFocus(WidgetId id) const
{
    return focusedWidget_ == id && !inputBlockedByModal() && !outsideModalPopup();
}

uint32_t Context::layoutNesting() const
{
    return static_cast<uint32_t>(childStack_.size()) + static_cast<uint32_t>(popupContentDepth_) +
           static_cast<uint32_t>(popupContentIndex_ + 1) + (comboContentOpen_ ? 1u : 0u) +
           (tooltipOpen_ ? 1u : 0u) +
           static_cast<uint32_t>(tableBase_) +
           (tableActive_ ? static_cast<uint32_t>(tableDepth_ - tableBase_) + 1u : 0u);
}

bool Context::outsideModalPopup() const
{
    for (int i = popupDepth_ - 1; i >= 0; --i)
        if (popups_[i].open && popups_[i].modal) return popupContentIndex_ < i;
    return false;
}

uint32_t Context::dockSlotIndex(DockSlot slot)
{
    const uint32_t index = static_cast<uint32_t>(slot);
    return index <= static_cast<uint32_t>(DockSlot::Bottom)
                   ? index
                   : static_cast<uint32_t>(DockSlot::Center);
}

Rect Context::dockSlotBounds(const DockSpaceState& dockSpace, DockSlot slot) const
{
    const Rect& outer = dockSpace.bounds;
    const float topHeight = outer.height - dockSpace.usedBottom;
    const float centerWidth = outer.width - dockSpace.usedLeft - dockSpace.usedRight;
    switch (slot)
    {
        case DockSlot::Left:
            return Rect(outer.x, outer.y, dockSpace.usedLeft, topHeight);
        case DockSlot::Right:
            return Rect(outer.x + outer.width - dockSpace.usedRight, outer.y, dockSpace.usedRight,
                    topHeight);
        case DockSlot::Bottom:
            return Rect(outer.x, outer.y + topHeight, outer.width, dockSpace.usedBottom);
        case DockSlot::Center:
        default:
            return Rect(outer.x + dockSpace.usedLeft, outer.y, centerWidth, topHeight);
    }
}

uint32_t Context::buttonIndex(PointerButton button)
{
    const uint32_t index = static_cast<uint32_t>(button);
    return index < 3u ? index : 0u;
}

} // namespace ig
