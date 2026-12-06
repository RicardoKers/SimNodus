<!-- source: USER_GUIDE.md sha256 641008d47007eeb79c445d75e32ac2e266df347dfc1082c94d4b31fdf0effe44 -->
# Guia do usuário do SimNodus

O SimNodus é um simulador para sala de aula: você desenha um circuito, aperta
F5 e ele continua rodando enquanto você pressiona botões, gira
potenciômetros e observa LEDs, medidores e o Analisador de sinais. Uma placa
Blue Pill (STM32F103C8) pode executar o seu próprio firmware dentro do
circuito. Este guia descreve a versão 0.20. Para
montar um primeiro circuito em cinco minutos, veja o
[início rápido](QUICK_START.md); para todos os detalhes do microcontrolador
simulado, veja [MICROCONTROLLER.md](MICROCONTROLLER.md).

Conteúdo: [Instalação](#instalação) · [A janela](#a-janela) ·
[Desenhando um circuito](#desenhando-um-circuito) · [Componentes](#componentes) ·
[Modelos](#modelos-de-dispositivos) · [Barramentos](#barramentos-e-distribuidores) ·
[Blocos](#blocos) · [Execução](#executando-uma-simulação) ·
[Registrador gráfico](#registrador-gráfico) · [Analisador de sinais](#analisador-de-sinais) · [Microcontrolador](#microcontrolador) ·
[Arquivos](#arquivos-exemplos-e-aulas) · [Preferências](#preferências) ·
[Linha de comando](#linha-de-comando) · [Solução de problemas](#solução-de-problemas) ·
[Limitações conhecidas](#limitações-conhecidas) ·
[Comunidade e ajuda](#comunidade-e-ajuda)

## Instalação

O SimNodus roda no Windows 10 e 11 de 64 bits e funciona offline; nada é
baixado enquanto você trabalha.

- **Instalador:** `SimNodus-<version>-windows-x64-setup.exe` instala só para
  você (sem precisar de direitos de administrador) ou para todos os
  usuários. Ele cria um atalho no menu Iniciar, um ícone opcional na área de
  trabalho e faz os arquivos `.snx` abrirem com um clique duplo. Para
  desinstalar, use Configurações do Windows > Aplicativos.
- **Portátil:** descompacte `SimNodus-<version>-windows-x64.zip` em qualquer
  lugar (um pendrive serve) e execute `simnodus.exe`.

Os downloads estão na [página de versões](https://github.com/RicardoKers/SimNodus/releases).
Suas configurações (tema, idioma, pastas de modelos, arquivos recentes,
disposição da janela) são guardadas por usuário do Windows; os projetos são
arquivos comuns, onde quer que você os salve.

## A janela

| Área | O que faz |
|---|---|
| **Componentes** (esquerda, Ctrl+1) | A árvore de componentes por categoria, com uma caixa de busca; os botões **+** e **−** ao lado dela (e o menu de contexto da árvore) abrem ou fecham todas as categorias de uma vez. A prévia abaixo mostra o símbolo, os pinos e uma breve descrição do componente selecionado |
| **Esquemático** (centro) | O desenho. A roda do mouse aplica zoom na posição do cursor, o botão do meio ou Espaço+arrastar move a vista, F enquadra o circuito |
| **Propriedades** (direita, Ctrl+2) | Valores do componente selecionado; durante a execução, suas tensões, correntes e potência ao vivo, a tensão de um fio ou rótulo selecionado e a leitura de uma ponta de prova selecionada |
| **Mensagens** (embaixo, Ctrl+3) | Verificações do circuito, mensagens do motor e do firmware. Clique duas vezes numa mensagem para mostrar o seu componente; Ctrl+C ou o menu de contexto copia as mensagens selecionadas (Copiar tudo copia todas) |
| **Barra de ferramentas** | Novo, Abrir, Salvar, Desfazer, Refazer, Fio, Ponta de prova, Executar, Pausar, Parar e a caixa de velocidade |
| **Barra de status** | Estado da execução, tempo simulado e a velocidade real em relação ao tempo real; a dica de ferramenta lista as aproximações da execução atual |

F11 oculta todos os painéis (foco no esquemático). **F1** (Ajuda > Atalhos
de teclado) lista todos os atalhos e gestos do mouse; Ajuda > Guia do
usuário abre este guia.

## Desenhando um circuito

### Inserindo componentes

Escolha um componente na árvore (clique duplo, Enter ou arraste-o para o
esquemático) e clique para colocá-lo; cada clique coloca mais uma cópia, e
Esc termina. Ctrl+R gira e Ctrl+E espelha, inclusive antes de colocar.
Atalhos de uma tecla: **R** resistor, **C** capacitor, **L** indutor,
**D** diodo, **G** terra, **V** fonte de tensão, **I** fonte de corrente,
**Shift+V** voltímetro, **Shift+I** amperímetro.

### Fios, rótulos e notas

| Ferramenta | Tecla | Como usar |
|---|---|---|
| Fio | W | Clique num pino para começar, clique para fazer as dobras, clique num pino ou num fio para terminar. Espaço troca a direção da quina; um clique duplo termina num ponto livre; Esc cancela |
| Rótulo de rede | N | Clique num fio ou pino e digite um nome. Rótulos com o mesmo nome ficam ligados sem fio; `GND` ou `0` é o terra. Dois nomes diferentes na mesma rede juntam as duas redes: as verificações avisam. Ctrl+E põe o nome do outro lado |
| Barramento | B | Veja [Barramentos e distribuidores](#barramentos-e-distribuidores) |
| Distribuidor | S | Veja [Barramentos e distribuidores](#barramentos-e-distribuidores) |
| Nota de texto | T | Clique onde o texto começa e digite, por exemplo, instruções para os alunos. Clique duas vezes numa nota para editá-la; um texto vazio a exclui |
| Ponta de prova | P | Veja [Analisador de sinais](#analisador-de-sinais) |

Um **círculo vermelho** marca um pino ou ponta de fio que não está ligado; um
**ponto** marca uma junção. Passar o mouse sobre um fio ou pino mostra o nome
da rede. Todo circuito precisa de um **terra** (menos um circuito só de
entradas e saídas digitais, portas lógicas e a RAM 16x4).

**Realçar uma rede:** aponte para um fio, um pino ou um rótulo de rede e
pressione **H** (Exibir > Realçar rede), ou clique nele com o botão direito
e escolha Realçar rede: todos os fios, pinos e rótulos dessa rede ficam
marcados em âmbar, e a barra de status lista os seus pinos. H de novo, Esc
ou botão direito > Limpar realce de rede termina o realce; com o mouse fora
do desenho, H usa o fio selecionado.

### Edição

| Ação | Como |
|---|---|
| Selecionar | Clique, Ctrl+clique para acrescentar, ou arraste um retângulo; Ctrl+A seleciona tudo |
| Mover | Arraste (os fios continuam ligados) ou use as setas (um passo da grade). Arrastar um fio sozinho move só o trecho sob o mouse; as pontas do fio ficam onde estão |
| Girar, espelhar | Ctrl+R, Ctrl+E |
| Excluir | Del |
| Área de transferência | Ctrl+C, Ctrl+X, Ctrl+V |
| Desfazer, refazer | Ctrl+Z, Ctrl+Y (toda edição, inclusive mover pontas de prova) |
| Mover um rótulo | Arraste o texto do nome ou do valor de um componente |

### Valores

Os valores aceitam notação de engenharia: `4k7`, `100n`, `2.2u`, `1meg` (um
`M` maiúsculo também significa mega; `m` é mili). Pressione Enter para
aplicar. Um valor inválido fica contornado em vermelho e não é aplicado.

## Componentes

| Categoria | Componentes |
|---|---|
| **Passivos** | Resistor, capacitor, indutor (ideais); potenciômetro; transformador (primário P1-P2, secundário S1-S2) |
| **Fontes** | Fonte de tensão CC, bateria (com resistência interna), fonte de corrente CC (saindo pelo +), fontes de tensão e de corrente ajustáveis (giradas durante a execução entre um limite inferior e um superior), fontes de tensão e de corrente controladas por tensão e por corrente (VCVS, VCCS, CCVS, CCCS), gerador de pulsos, gerador senoidal, painéis solares de 1 W, 5 W, 10 W e 20 W, baterias de íon-lítio e LiFePO4 (com ou sem proteção), terra |
| **Chaves e controles** | Chave SPST, chave reversível SPDT, botões NA (fechado enquanto pressionado) e NF (aberto enquanto pressionado) com repique dos contatos opcional; entrada digital (um pino em 0 V ou em 3,3 V ou 5 V, trocado com um clique: um nível lógico sem fonte, chave e resistor; pequena o bastante para empilhar nos pinos de um chip); uma tecla do teclado para cada um deles; teclado matricial 4x4; módulo joystick de dois eixos |
| **Instrumentos** | Voltímetro (entrada de 1 GΩ), amperímetro (ideal; corrente entrando pelo +), registrador gráfico (dois canais traçados no esquemático durante toda a execução, veja [Registrador gráfico](#registrador-gráfico)) |
| **Semicondutores** | Diodo (silício), Schottky, germânio, Zener, LED (acende conforme a corrente, cor selecionável), transistores NPN e PNP, MOSFETs canal N e canal P (corpo ligado à fonte) |
| **Modelos simplificados** | Modelos didáticos: diodo com tensão direta fixa; NPN e PNP com Vbe fixo, um beta mostrado no símbolo e uma tensão de saturação |
| **Circuitos integrados** | Amplificador operacional (comportamental ou modelo de fabricante, alimentado por V+ e V-); regulador 78xx (ajuste Vout); regulador de 3,3 V de baixo dropout; LM317 (OUT 1,25 V acima de ADJ); referência shunt TL431 (2,495 V entre REF e A); temporizador 555 |
| **Portas lógicas** | NOT, AND, OR, NAND, NOR, XOR (tipo 74HC, com alimentação oculta) |
| **CIs lógicos (DIP)** | Chips 74HC e CD4000 reais, com cada pino na posição do encapsulamento e VCC/GND para ligar: 74HC00, 74HC02, 74HC04, 74HC08, 74HC14 (Schmitt), 74HC32, 74HC86, 74HC74, 74HC138, 74HC157, 74HC245, 74HC161, 74HC193, 74HC165, CD4017 (o 74HC595 está em Chips para microcontroladores) |
| **Flip-flops e contadores** | Latches D e SR; flip-flops D, JK e T (borda de subida); contador de 4 bits, contador de décadas, registrador de deslocamento de 4 bits. Q̅ e CLR podem ficar desligados |
| **Displays** | Saída digital (mostra o nível do seu pino, 0 ou 1, e acende enquanto ele é 1; a contraparte da entrada digital); displays de 7 segmentos (catodo comum, anodo comum) com a pinagem de um display real; um display de 7 segmentos com 4 dígitos e uma matriz de LEDs 8x8 para multiplexação, também como matriz digital, bem mais rápida (pontos acesos pelos níveis lógicos, sem LEDs no circuito); um LCD de caracteres (HD44780, 1-4 linhas de 8-40 caracteres) que mostra o texto no esquemático e funciona com uma placa; um OLED SSD1306 de 128x64 ou 128x32 (I2C) que mostra sua imagem; uma fita de LEDs RGB WS2812B; decodificadores 4511 (CMOS, catodo comum) e 7447 (TTL, anodo comum, coletor aberto) com todos os pinos do chip; decodificadores hexadecimais genéricos 0-F |
| **Potência e interface** | Optoacopladores PC817 (4 pinos) e 4N25 (6 pinos, com a base), MOSFET de potência IRLZ44N (nível lógico), regulador buck LM2596 (chip e módulo ajustável), controlador PWM TL494, transceptores RS-485 MAX485 e RS-232 MAX232 |
| **Motores e movimento** | Ponte H dupla L298, matriz Darlington ULN2003, motor de passo bipolar, motor de passo unipolar 28BYJ-48, encoder rotativo, servo de modelismo (os motores de passo mostram o ângulo do eixo, o servo o seu braço) |
| **Eletromecânicos** | Buzzers ativo e passivo (com som no Windows), lâmpada (acende conforme a corrente), relé (bobina e contato reversível; acrescente um diodo de roda livre), motor CC (mostra a velocidade; a carga é arrastada durante a simulação, de 0 a 100 % do torque de rotor travado, e a corrente sobe enquanto a velocidade cai) |
| **Memórias** | ROM paralela e RAM estática de 16 bytes a 64 KB (A0-A15, D0-D7, CE, OE, WE), com ou sem placa; conteúdo de arquivos `.bin` ou Intel `.hex` e no Visualizador de memória; RAM 16x4 didática (16 palavras de 4 bits listadas no símbolo) |
| **Conversores** | Conversores A/D e D/A ideais de 4, 8, 10 ou 12 bits; a referência é um pino (VREF), e os níveis lógicos seguem uma alimentação oculta, como nas portas |
| **Microcontroladores** | Blue Pill (STM32F103C8) executando o seu firmware ELF; ESP32-C3-DevKitM-1 e ESP32-C3 SuperMini executando uma imagem da flash (`.bin`), experimental (veja [MICROCONTROLLER.md](MICROCONTROLLER.md#placa-esp32-c3-experimental)); chips ATmega8-PU e ATmega8A-PU executando firmware `.hex` ou `.elf` com os seus fusíveis (veja [MICROCONTROLLER.md](MICROCONTROLLER.md#atmega8-e-atmega8a)); ATmega328P-PU e ATmega328-PU, experimentais (veja [MICROCONTROLLER.md](MICROCONTROLLER.md#atmega328-e-atmega328p-experimental)); ATmega32-PU e ATmega32A-PU (PDIP-40), experimentais (veja [MICROCONTROLLER.md](MICROCONTROLLER.md#atmega32-e-atmega32a-experimental)); Arduino UNO R3 com Optiboot, gravado pela IDE do Arduino, experimental (veja [MICROCONTROLLER.md](MICROCONTROLLER.md#arduino-uno-experimental)) |
| **Chips para microcontroladores** | Registrador de deslocamento 74HC595, driver de display de LED MAX7219, EEPROM 24C02, sensor de temperatura LM75, expansor de E/S PCF8574, sensor de pressão BMP280, acelerômetro e giroscópio MPU6050, relógio de tempo real DS3231, sensor de cor TCS34725 (I2C); conversor A/D MCP3208, potenciômetro digital MCP41010, flash W25Q32, cartão microSD (SPI); amplificador de célula de carga HX711; sensores DS18B20 (1-Wire), DHT22/DHT11 e HC-SR04; funcionam com a placa a que estão ligados, ou sozinhos (veja [MICROCONTROLLER.md](MICROCONTROLLER.md#chips-para-microcontroladores)) |
| **Sensores** | Sensores indutivos de proximidade NPN e PNP (24 V), transmissor 4-20 mA a dois fios, sensor de movimento PIR HC-SR501, sensor de temperatura LM35, termistor NTC, PT100/PT1000, termopar tipo K, LDR, fotodiodo BPW34, sensor de corrente ACS712, célula de carga (ponte de extensômetros), chave Hall A3144, solenoide |
| **Blocos** | Porta de bloco, para transformar um circuito em bloco |
| **E/S externa** | Entradas e saídas de bit e de palavra que trocam sinais com outro programa, como uma planta virtual; Porta serial, uma porta serial do computador no circuito (veja abaixo) |

Observações sobre alguns componentes:

- **Potenciômetro:** a seta no corpo indica o cursor, e a porcentagem ao
  lado (0 % no pino 1). Ajuste em Propriedades > Posição ou, durante a
  execução, arraste o potenciômetro ou gire a roda do mouse sobre ele.
- **Fontes ajustáveis:** durante a execução, arraste-as para cima (ou gire a
  roda do mouse para cima) para aumentar o valor e para baixo para
  diminuí-lo; o valor vai do limite inferior (0 %) ao limite superior
  (100 %) e aparece no símbolo.
- **Sensores:** a grandeza que um sensor mede (temperatura, luz, campo
  magnético, carga) é definida em Propriedades e, durante a execução,
  alterada arrastando o sensor para cima ou para baixo ou girando a roda
  sobre ele, dentro da faixa do sensor (luz em escala logarítmica, de
  0,1 lux a 100 mil lux); o símbolo a mostra. Os modelos usam os valores
  típicos das folhas de dados: LM35 10 mV/°C (alimentação de 4 a 30 V; 0 V
  abaixo de 0 °C, como no circuito básico), NTC pelo modelo beta, PT100 pela
  IEC 60751, tipo K pelas tabelas do NIST com a junta fria nos terminais,
  LDR como o GL5528 (sem tempo de resposta), BPW34 com cerca de 50 µA por
  1000 lux, ACS712 com VCC/2 + sensibilidade × corrente, célula de carga com
  saída = excitação × sensibilidade × carga / capacidade, A3144 com coletor
  aberto e pontos de operação e liberação (precisa de pull-up).
  Autoaquecimento, ruído e tempos de
  resposta ficam de fora. O êmbolo do solenoide aparece recolhido acima de
  60 % da corrente nominal e solto abaixo de 25 %; sua corrente é mostrada.
  O exemplo 36 mostra quatro deles.
- **Conversores A/D e D/A:** ideais e contínuos: o código do ADC é
  floor(2^N × VIN / VREF) a todo instante (sem clock, sem tempo de
  amostragem), e D0 é o bit menos significativo; o DAC fornece
  OUT = VREF × código / 2^N atrás de 10 Ω. As entradas comutam em VDD/2. O
  exemplo 31 mostra a escada de 4 bits.
- **Teclado 4x4:** durante a execução, segure o mouse sobre uma tecla: ela
  liga a sua linha (R1-R4) à sua coluna (C1-C4) até você soltar. Uma tecla
  por vez. O exemplo 30 faz a varredura dele com uma Blue Pill.
- **Módulo joystick:** como o KY-023, dois potenciômetros de 10 kΩ entre
  +5V e GND dão VRx e VRy, e empurrar a alavanca fecha SW com o GND
  (acrescente um pull-up, ou use o interno da placa). Durante a execução,
  arraste a alavanca: o botão segue o mouse nos dois eixos (direita e cima
  sobem VRx e VRy) e volta ao centro quando você solta (Propriedades >
  Retorno por mola desliga isso); clique no quadrado SW para empurrá-la. A roda
  do mouse move X e Shift com a roda move Y. Numa placa de 3,3 V, alimente o
  módulo com 3,3 V. O exemplo 61 o lê com uma Blue Pill.
- **Painéis solares:** um modelo de um diodo ajustado pelos valores do
  datasheet nas STC (1000 W/m², 25 °C): tensão de circuito aberto, corrente
  de curto-circuito, a tensão e a corrente de máxima potência, as células em
  série e os coeficientes de temperatura, todos editáveis em Propriedades (os
  modelos prontos são painéis de 1 W e 5 W com 12 células e de 10 W e 20 W
  com 36 células). O fator de idealidade é ajustado em cada modelo pronto
  para que a máxima potência caia em Vmp; depois de editar os valores do
  datasheet, a curva ainda passa por eles com cerca de 1 % de erro. Durante
  a execução, arraste o painel ou gire a roda do mouse para mudar a
  irradiância (0 a 1200 W/m²) e use Shift com a roda para a temperatura das
  células (-20 a 85 °C); os dois valores aparecem junto ao símbolo, e os
  valores ao vivo em Propriedades acrescentam a corrente e a potência do
  painel. O símbolo mostra a potência retirada como fração do
  ponto de máxima potência na luz e na temperatura atuais (calculado pelo
  mesmo modelo), então um MPPT pode ser avaliado: cerca de 100 % no máximo.
  Sombreamento parcial, diodos de bypass, espectro e o comportamento térmico
  do painel ficam de fora. O exemplo 62 segue o máximo com uma Blue Pill e
  uma carga eletrônica.
- **Baterias de lítio:** íon-lítio (NMC/LCO, 3,0-4,2 V por célula) e
  LiFePO4 (2,5-3,65 V), de 1 a 4 células em série, com um modelo de
  Thevenin: a tensão de circuito aberto pelo estado de carga (curvas típicas
  a 25 °C), uma resistência série e um par RC. Defina a capacidade, o estado
  de carga inicial e a **aceleração do tempo**, que divide a capacidade e a
  constante de tempo do RC para que uma carga de horas aconteça em minutos
  com as mesmas tensões e correntes (120 = uma hora em 30 s); o símbolo
  mostra o estado de carga. As resistências padrão são as de uma célula de
  2500 mAh (íon-lítio) ou de 1500 mAh (LiFePO4); células menores têm mais.
  Acima de 100 % a tensão sobe bruscamente, então uma sobrecarga aparece. As
  versões **com proteção** agem como um DW01 com dois MOSFETs: a carga para
  acima de 4,25 V por célula (3,75 V no LiFePO4) até a célula cair a 4,15 V
  (3,6 V), a descarga para abaixo de 2,5 V (2,0 V) até ela voltar a 3,0 V
  (2,5 V); o outro sentido ainda passa por um diodo. Temperatura,
  envelhecimento, autodescarga e a histerese da tensão ficam de fora. O
  exemplo 63 carrega uma célula com um carregador CC/CV com LM317.
- **Motores BLDC e PMSM, ponte trifásica (experimentais):** três
  enrolamentos em estrela com força contraeletromotriz trapezoidal (BLDC) ou
  senoidal (PMSM), inércia, atrito, uma carga arrastada durante a execução e
  três saídas Hall de coletor aberto (acrescente pull-ups) com os códigos
  A B C = 101, 100, 110, 010, 011, 001 para os setores que acionam U+V-,
  U+W-, V+W-, V+U-, W+U-, W+V-. A ponte tem IN (o PWM) e EN (ligada, ou a
  saída aberta) por fase; a versão **com medição de corrente** também dá a
  corrente de cada fase em SO1-SO3 como 1,65 V + 0,2 V/A (em linha, como sua
  média por passo). O exemplo 64 faz a comutação em seis passos pelos
  sensores Hall numa Blue Pill; o exemplo 65 faz controle por orientação de
  campo (transformadas de Clarke e Park, malhas PI de id e iq, razões
  cíclicas vetoriais) em ponto fixo com as saídas de medição de corrente. Velocidade medida com PWM de 10 kHz
  (experimento E-11): seis passos cerca de 0,35x do tempo real, comutação
  senoidal cerca de 1x, controle por orientação de campo cerca de 0,3x (um
  par de conversões do ADC a cada período do PWM); um PWM de 5 kHz, mais lento que o passo de 100 µs, e
  as bordas exatas do microcontrolador são bem mais lentos.
- **Fontes controladas:** os pinos de controle C+ e C- ficam à esquerda. Uma
  fonte controlada por tensão apenas sente a tensão entre eles (1 GΩ); uma
  fonte controlada por corrente sente a corrente que flui de C+ para C-, por
  isso os seus pinos de controle são um curto-circuito, como um amperímetro:
  ligue-os em série.
- **Displays de 7 segmentos e decodificadores:** um resistor por segmento;
  vários displays lado a lado formam um número (qualquer um dos pinos COM
  pode ser usado). No 4511, ligue LT e BI em nível alto e LE em nível baixo
  e conecte VDD/VSS; no 7447, conecte VCC e GND; RBI/RBO apagam os zeros à
  esquerda. Cada segmento acende conforme a sua própria corrente, com brilho
  total a 10 mA.
- **Temporizador 555:** os pinos e o comportamento do NE555: TRIG abaixo de
  1/3 de VCC inicia uma saída em nível alto, THR acima de 2/3 de VCC (CTRL)
  a encerra e descarrega DIS; ligue RESET a VCC (ele pode ficar aberto) e
  ponha 10 nF de CTRL para GND, como na folha de dados. Circuitos astáveis e
  monoestáveis dão os tempos da folha de dados (exemplo 34). O nível alto da
  saída é VCC menos 1,7 V (Propriedades: 0 para um 555 CMOS).
- **Reguladores:** a corrente de entrada é a corrente da carga mais alguns
  mA; com tensão de entrada insuficiente, a saída cai (dropout).
- **CIs lógicos (DIP):** desenhados como o encapsulamento visto de cima, com
  o pino 1 no alto à esquerda, ao lado do chanfro, para que a ligação seja a
  mesma da protoboard. Sem VCC e GND o chip não faz nada; a corrente das
  saídas vem do pino VCC. As portas, o 74HC138, o 74HC157, o 74HC245 e o
  74HC74 são SPICE comportamental (as entradas comutam em VCC/2, o 74HC14 em
  cerca de 0,53 e 0,31 VCC, então um oscilador RC roda na frequência real;
  saídas de 50 Ω). O 74HC161, o 74HC193, o 74HC165 e o CD4017 funcionam como
  chips digitais, como os chips para microcontroladores: instantâneos com uma
  placa ou outro chip, mas as entradas vindas do resto do circuito chegam até
  0,1 ms atrasadas (clocks de até alguns kHz). Pinos de portas não usadas
  podem ficar abertos; suas entradas leem nível baixo. O exemplo 37 é um
  sequencial de LEDs com um 74HC14 e um CD4017.
- **Motores e movimento:** as saídas do L298 comutam para VS ou SENS por
  cerca de 1,3 Ω (2,6 V perdidos a 1 A) e ficam soltas enquanto seu enable
  está em baixo; como o chip, ele não tem diodos de roda livre, então ponha
  quatro por motor (exemplo 41). Os motores de passo avançam um passo a cada
  passo das correntes das bobinas, sem força contraeletromotriz nem inércia
  (nunca perdem passos). O encoder rotativo é arrastado ou girado com a roda
  durante a simulação, um detent por passo da roda, 20 detents por volta; sua
  chave de pressão é um botão separado. O servo segue a largura de pulso em
  SIG (0,5-2,5 ms por padrão) a 600°/s.
- **Buzzers:** durante a simulação, os buzzers soam pelos alto-falantes do
  computador (Windows; Simular > Som desliga) e mostram a frequência em que
  soam. O ativo tem o próprio tom (2,3 kHz por padrão) quando recebe a tensão
  nominal; o passivo soa na frequência da onda quadrada aplicada (o PWM de um
  timer, como com `tone()`), até alguns kHz, medida nas simulações
  interativas. Com vários buzzers, ouve-se o tom mais alto. Exemplo 42.
- **Sensores de automação:** os sensores indutivos (BN marrom +24 V, BU azul
  0 V, BK saída) comutam abaixo da distância sensora, com 10 % de histerese,
  enquanto você arrasta o alvo; o transmissor 4-20 mA precisa de cerca de 8 V
  na malha; a saída do PIR fica em alto pelo tempo de atraso depois que você
  solta o mouse sobre ele. Exemplo 43.
- **Potência e interface:** os modelos do LM2596 são médios: a saída segue a
  malha de regulação (FB em 1,23 V, ou o trimpot do módulo arrastado durante
  a simulação) até 3 A e 1,5 V abaixo da entrada, e a entrada consome a
  potência de saída dividida por 85 %; o chaveamento de 150 kHz e sua
  ondulação ficam de fora. O TL494 oscila em 1,1 / (RT × CT) no pino CT e
  precisa de passos de tempo bem menores que o seu período: use o modo
  transitório ou uma frequência baixa. A bomba de carga do MAX232 não é
  simulada (seus trilhos de ±8,5 V são internos), mas uma placa real precisa
  dos seus quatro capacitores. Os **optoacopladores** têm um LED
  infravermelho (cerca de 1,2 V a 10 mA) e um fototransistor NPN real: a
  corrente de coletor é CTR × a corrente do LED (uma propriedade: PC817
  100 %, 4N25 50 %) até o transistor saturar, e ele chaveia em
  microssegundos. O CTR não muda com a corrente nem com a temperatura, como
  muda nos chips. A base do 4N25 (pino 6) pode ficar aberta. Modelos
  aproximados.
- **Portas lógicas e flip-flops** funcionam com uma alimentação oculta, por
  isso você liga apenas os seus pinos lógicos. As saídas são tensões reais:
  um LED numa saída precisa de um resistor em série.
- **Entradas e saídas digitais** cabem nos pinos de um chip, a 2 passos da
  grade um do outro, então várias se empilham nas suas entradas e saídas
  (exemplo 75). A saída lê 1 acima da metade do seu nível (1,65 V ou 2,5 V)
  através de 1 GΩ, mostra 0 ou 1 e acende na sua cor enquanto está em 1.
  Um circuito só de entradas e saídas digitais, portas lógicas e a RAM 16x4
  não precisa de símbolo de terra: todos se referem ao terra do circuito
  internamente.
- **RAM 16x4:** uma memória para aprender como uma funciona. A0-A3
  escolhem uma de 16 palavras de 4 bits e Q0-Q3 sempre a mostram; enquanto
  WE está em 0 a palavra recebe D0-D3, e quando WE volta a 1 ela os guarda.
  Uma escrita exige que WE tenha estado em 1 antes (no início de uma
  simulação os níveis sobem um depois do outro). O símbolo lista as 16
  palavras, a selecionada marcada (azul na leitura, vermelho na escrita); a
  propriedade Conteúdo define as palavras no início (16 dígitos
  hexadecimais, a palavra 0 primeiro). Sem pinos de alimentação: o nível é
  uma propriedade.
- **Tipos de diodo:** cada um tem o seu próprio símbolo e lista os modelos
  do seu tipo.
- **E/S externa:** entradas e saídas de bit e de palavra trocam seus sinais
  com outro programa enquanto a simulação roda, por exemplo uma planta
  industrial virtual. Cada componente tem um endereço, enviado exatamente
  como escrito (`%IX0.10`, `%QW2`). Uma entrada de bit aciona o seu pino com
  0 V ou com o seu nível alto (3,3 V); uma entrada de palavra aciona uma
  tensão escalonada a partir da sua faixa de palavras (0–1000 corresponde a
  0–3,3 V por padrão; Propriedades altera as duas faixas). Uma saída de bit
  envia se o seu pino está acima do limiar, e uma saída de palavra envia a
  tensão do seu pino escalonada para a faixa de palavras. A polaridade
  *invertida* troca verdadeiro e falso. As entradas podem ser clicadas ou
  arrastadas à mão enquanto nada estiver conectado. O circuito precisa de um
  terra. **Simular > E/S externa** (só aparece em projetos com esses
  componentes) define o host do servidor, a porta (127.0.0.1:8765 por
  padrão) e o período (20 ms). A cada período o SimNodus envia um objeto
  JSON por linha com todas as saídas (`{"%QX0.0": true, "%QW1": 512}`) e
  aplica as entradas com que o servidor responde. Pausar ou parar envia
  false e 0 para todas as saídas, porque esses programas mantêm o último
  comando. O link funciona em tempo real, por isso os resultados não são
  repetíveis; execuções de agentes sem a janela não o usam.
- **Porta serial (computador):** uma porta serial deste computador no
  circuito, como um adaptador USB-serial em níveis TTL. Ligue o seu TX ao RX
  da placa, o seu RX ao TX da placa e o seu GND ao terra. Escolha a **Porta**
  em Propriedades (a lista mostra as portas que o computador tem agora; outro
  nome pode ser digitado) e a taxa, os bits de dados, a paridade, os bits de
  parada e o nível (3,3 ou 5 V, TX em repouso alto). A porta abre quando a
  simulação começa e fecha quando ela para; uma porta ausente ou ocupada é
  uma mensagem no painel Mensagens e a execução continua sem ela, então um
  projeto de outro computador ainda abre e roda. Os bytes que o circuito
  envia ao RX saem pela porta; os bytes que chegam à porta saem no TX, um
  quadro após o outro. Abra a mesma porta num programa de terminal (PuTTY, o
  Monitor Serial do Arduino) ou no seu próprio programa. Rode em velocidade
  de tempo real (o padrão): a porta é lida a cada milissegundo de tempo
  simulado, então uma execução mais lenta repassa os bytes do computador mais
  tarde. `loopback` devolve o que recebe, para testar um circuito sem
  adaptador. Nos pinos de uma placa qualquer taxa funciona sem *Bordas exatas
  do microcontrolador*; um circuito entre o componente e a placa (um
  conversor de nível) vê o passo de tempo do circuito. Exemplo 44.

## Modelos de dispositivos

Selecione um transistor, MOSFET, diodo ou amplificador operacional:
**Propriedades > Modelo** lista os componentes internos (2N2222A, BC547B,
1N4007, 1N5819, IRF540N, ...) e os modelos das suas pastas de modelos. Os
modelos internos são aproximações do SimNodus de valores típicos de folhas
de dados, feitas para o ensino.

**Seus próprios modelos (Ferramentas > Pastas de modelos):** liste as pastas
que contêm arquivos `.lib`, por exemplo copiados do site de um fabricante. A
pasta padrão é `Documents/SimNodus/models`; é possível acrescentar quantas
pastas quiser.

- Linhas `.model` aparecem nos componentes do tipo correspondente (modelos
  de diodo marcados com `type=` aparecem no tipo de diodo correspondente;
  exemplo 19).
- Blocos `.SUBCKT` (por exemplo um modelo de LM358, TL072 ou TIP120)
  aparecem em amplificadores operacionais, transistores, MOSFETs e diodos.
  **Pinos...** define qual porta do subcircuito corresponde a qual pino; os
  comentários do arquivo costumam indicar a ordem.
- **Inserir > Subcircuito...** insere qualquer `.SUBCKT` das pastas como um
  componente próprio (um LM555, um ULN2003, um amplificador de áudio...): uma
  caixa com um pino por porta, a primeira metade descendo pelo lado esquerdo
  e o restante subindo pelo lado direito, como no chip, com os nomes do
  arquivo. O exemplo 35 usa um driver Darlington de quatro canais de
  `examples/models/darlington_array.lib`. Subcircuitos com chaves ou modelos
  digitais (XSPICE) podem não manter o seu estado interno entre os segmentos
  de 1 s de uma execução interativa; o painel Mensagens avisa, e uma
  execução transitória é exata.
- Um modelo escolhido é copiado para o projeto, então o projeto abre em
  outros computadores sem a pasta.
- Linhas ou parâmetros que o SimNodus não consegue usar são listados no
  painel Mensagens.

## Barramentos e distribuidores

Pressione **B** e desenhe um barramento como um fio; um clique duplo o
termina. Dê um nome a ele com um rótulo de rede, por exemplo `D`. O bit 3 do
barramento `D` é a rede `D3`.

Pressione **S** para inserir um distribuidor e informe as larguras dos seus
pinos de cada lado, como no simulador *Digital*: `8` à esquerda e `8*1` à
direita separa um barramento de 8 bits em fios; `1,1,1,1` e `4` juntam
quatro fios num barramento; `4` e `2,2` o dividem em dois barramentos.
Distribuidores do mesmo barramento ligam os bits iguais. Exemplo 18.

## Blocos

Um bloco é um circuito que você desenhou uma vez e insere muitas vezes,
mostrado como um retângulo com pinos.

1. Desenhe o estágio num projeto próprio e marque as suas conexões com
   componentes **Porta de bloco** (Blocos, na árvore): dê a cada uma um nome
   (IN, OUT, VCC, ...) e o lado do retângulo em que o pino fica. Salve-o.
2. Em outro projeto, escolha **Inserir > Bloco...** e selecione esse
   arquivo. Insira-o quantas vezes precisar.
3. O projeto guarda uma cópia do bloco. Clique duas vezes num bloco para
   alterar o seu arquivo; depois de editar o projeto do bloco, clique em
   **Atualizar** em Propriedades (ou reabra o projeto) para usar a nova
   versão.

O exemplo 20 usa `examples/blocks/RC_lowpass.snx` duas vezes.

## Executando uma simulação

| Tecla | Ação |
|---|---|
| **F5** | Executar |
| **F6** | Pausar e continuar (o botão Pausar fica pressionado enquanto está pausado) |
| **Shift+F5** | Parar |

Antes de uma execução, o SimNodus verifica o circuito (terra, pinos
desligados, valores inválidos) e lista os problemas no painel Mensagens.

Durante a execução:

- **Teclas do teclado.** Chaves, botões e entradas digitais têm a
  propriedade **Tecla do teclado**: uma letra, um dígito, ou `Up`, `Down`,
  `Left`, `Right`, `Space`. Durante a execução, a tecla opera a peça como o
  mouse: cada toque alterna uma chave ou uma entrada digital, e um botão
  fica pressionado enquanto a tecla está segurada. A tecla aparece ao lado
  do símbolo, e várias peças podem usar a mesma. O diagrama precisa estar
  com o teclado: clique nele uma vez depois de iniciar. Uma tecla dada a
  uma peça deixa de fazer o que faz no editor enquanto a simulação roda
  (exemplo 72).
- Clique numa **chave** ou numa **entrada digital** para alterná-la; segure
  o mouse sobre um **botão**;
  arraste ou use a roda num **potenciômetro**. Os sensores funcionam do mesmo
  jeito: arraste ou gire a roda sobre um LM75, DS18B20 ou DHT22 (temperatura;
  Shift com a roda para a umidade do DHT22) ou um HC-SR04 (distância); o valor
  aparece ao lado do símbolo.
- Um clique no nome ou no valor de uma peça, ou Ctrl+clique, seleciona a
  peça em vez de acionar o seu controle, para ver as suas propriedades e os
  valores ao vivo. Um potenciômetro ou um sensor também é selecionado por um
  clique sem arrastar.
- LEDs, lâmpadas e segmentos de displays acendem conforme a corrente, com a
  média dos últimos 20 ms, como o olho vê um display multiplexado, e com o
  brilho que o olho perceberia (um LED com poucos miliamperes parece
  claramente aceso); os medidores mostram a leitura; o contato do relé se
  move; o motor mostra a velocidade.
- Passe o mouse sobre um fio para ver a sua tensão. **Exibir > Mostrar
  tensões** colore os fios.
- Selecione um componente para ver as suas tensões, corrente e potência ao
  vivo em Propriedades (valores abaixo de um picovolt ou um picoampère
  aparecem como 0).
- A **caixa de velocidade** define a velocidade em relação ao tempo real
  (0,001x a 100x, ou Máxima); 10x e 100x servem a experimentos lentos, de
  minutos ou horas. A barra de status mostra a velocidade
  efetivamente alcançada.
- Alterar o circuito pede para parar antes. Um novo valor de uma peça (um
  resistor, um capacitor, a tensão de uma fonte) vale na hora numa execução
  interativa: a simulação continua do estado atual com ele, como na troca de
  segmento. Um valor que muda a estrutura do circuito (um modelo com outros
  nós), o firmware de uma placa e as execuções transitórias valem na próxima
  execução.

### Configurações da simulação

**Simular > Configurações da simulação** escolhe o modo. Os dois modos
começam com capacitores descarregados e indutores sem corrente.

| Modo | Uso | Configurações |
|---|---|---|
| **Interativo** (padrão) | Execução contínua com a qual você pode interagir | Passo de tempo máximo: 100 µs (padrão), 10 µs (sinais rápidos, mais CPU), 1 µs (máximo detalhe: cerca de dez vezes mais lento que 10 µs; o analisador passa a guardar os últimos 0,2 s em resolução completa e as partes mais antigas como o menor e o maior valor de cada 250 µs) ou 1 ms (circuitos lentos). Duração do segmento de 0,5 a 2 s (o motor recomeça a cada segmento para limitar a memória). *Bordas exatas do microcontrolador* (veja abaixo) |
| **Transitório** | Um intervalo de tempo fixo, calculado por completo e depois aberto no analisador | Tempo final e passo de tempo máximo |

As bordas de chaves e geradores são resolvidas no passo de tempo. Com um
microcontrolador, **Bordas exatas do microcontrolador** dá ao circuito um
ponto de tempo em cada borda do firmware, para que PWM e outras ondas
quadradas fiquem exatas no osciloscópio; as execuções ficam mais lentas.

### Motor analógico por eventos (experimental)

**Simular > Motor analógico por eventos (experimental)** resolve o circuito
no motor analógico próprio do SimNodus em vez do ngspice. É uma
configuração do SimNodus neste computador, não do projeto: continua ligada
nas próximas execuções e projetos até ser desligada, e só muda enquanto
nenhuma simulação está rodando.

- Resolve circuitos de resistores, capacitores, indutores, fontes, chaves,
  diodos, LEDs, transistores bipolares e MOSFETs, subcircuitos feitos
  deles (um array Darlington de fabricante), os motores (CC, de passo,
  BLDC e PMSM) com seus drivers, e peças cujos modelos são funções suaves
  de uma tensão cada, como os reguladores e a referência de tensão, os
  sensores (temperatura, luz, Hall, indutivo, PIR, o transmissor 4-20 mA)
  e a célula de íon-lítio dos exemplos, com ou sem uma placa de
  microcontrolador, nos dois modos. Um circuito com uma peça que ele ainda
  não resolve (entre os exemplos, o painel solar e o buzzer passivo) roda
  no ngspice como antes.
- Nas execuções interativas, as peças lógicas rodam nele como elementos
  digitais: as portas, os chips lógicos, os flip-flops, latches, contadores
  e o registrador de deslocamento, os decodificadores de 7 segmentos, o 555,
  os conversores A/D e D/A e a saída digital. Cada entrada muda exatamente
  quando a tensão cruza o limiar da peça, e cada saída muda em degrau depois
  do atraso da peça (cerca de 7 ns; 3 ns no 555, nenhum no conversor D/A e
  na saída digital), pela mesma resistência de saída do ngspice, em vez de
  subir em rampa nesses poucos nanossegundos; um pulso mais curto que o
  atraso não passa. Mensagens lista essas peças: *Digital elements
  (outputs step after their delay): U1 (74HC00 quad NAND gate, 7 ns),
  ...*. Um circuito com um bloco mantém os modelos do ngspice das peças.
- O painel Mensagens informa o motor de cada execução: *Analog engine:
  SimNodus events (experimental)* com o que ele aproxima, ou *Analog
  engine: ngspice* com as peças que o motor por eventos não consegue
  rodar. Durante a execução, a barra de status mostra *Interativo, motor
  por eventos, experimental*.
- O circuito é uma solução contínua, sem segmentos, com pontos no passo de
  tempo máximo, dos dois lados de cada mudança de entrada (uma borda do
  firmware, uma chave, um botão) e de cada instante de comutação (um diodo
  que começa a conduzir), e onde um degrau rápido já se acomodou, de modo
  que um degrau aparece como degrau. As bordas do microcontrolador são sempre
  exatas, então *Bordas exatas do microcontrolador* aparece ligada e
  travada nas configurações enquanto a opção está ligada; o projeto mantém
  a própria configuração para o ngspice.
- Diodos e LEDs são segmentos de reta, uma aproximação listada em
  Mensagens. As correntes de um transistor são as do seu modelo do ngspice
  nos pontos de uma grade das suas duas tensões de controle, e retas entre
  eles (a poucos por cento do ngspice em chaves e em CC); as capacitâncias
  ficam nos valores de polarização zero e os tempos de trânsito ficam de
  fora. Num amplificador isso é uma aproximação didática: o ganho confere a
  cerca de 1 %; a distorção, só na ordem de grandeza.
- A força contraeletromotriz, o torque, a carga e os sensores Hall de um
  motor dependem da sua velocidade e do seu ângulo, que mudam devagar
  perto das suas correntes: são calculados exatamente em cada instante de
  comutação e pelo menos a cada 20 µs, e seguem uma reta entre eles.
  Mensagens os lista: *B_M1_eu, ...: sampled at every event and at least
  every 20 µs, a straight line (value and slope) in between*. Nos exemplos
  de motores, a velocidade e as correntes de fase conferem com o ngspice a
  cerca de 0,6 %; ao longo de segundos o ângulo do rotor se afasta um pouco
  do do ngspice, como acontece entre duas execuções do próprio ngspice
  com passos de tempo diferentes.
- Uma função suave de uma tensão dentro de uma peça (o `tanh` de um
  regulador ou de um sensor, a curva de tensão de uma célula dada por
  pontos, o produto de duas funções da tensão de catodo do TL431) vira
  segmentos de reta com um instante de comutação em cada junção, como um
  diodo: o `tanh` a 0,001 do seu ±1, uma curva dada por pontos
  exatamente, um produto a 0,1 % do seu maior valor em cada segmento.
  Mensagens os lista: *B_U2_out: tanh of an unknown as 40 linear pieces
  (within 0.1 %)*. O estado de comutação de um sensor (os sensores Hall e
  indutivos, com sua histerese) é resolvido de novo a cada mudança de
  entrada, a partir do estado em que estava, e assim mantém a histerese;
  o microssegundo que ele leva para se acomodar no ngspice fica de fora:
  *st_u2: a part's fast internal state, solved at each input change from
  where it was (its settling left out)*. Nos exemplos com essas peças, as
  saídas conferem com o ngspice a 0,1 % do fundo de escala. Resta uma
  diferença no exemplo de sensores: com o sensor Hall desligado, o catodo
  do seu LED fica perto de 5 V em vez dos 3,75 V do ngspice, porque os
  segmentos de reta do LED não são ajustados nos nanoampères que então
  passam; o LED fica apagado nos dois.
- É experimental: foi medido contra o ngspice num conjunto de circuitos de
  teste e nos exemplos (experimentos E-13 e E-14), não em todo circuito.
  Quando um resultado
  importa, desligue a opção e compare com o ngspice.

## Registrador gráfico

O **Registrador gráfico** (Instrumentos) é um gráfico colocado no
esquemático, para experimentos lentos, de segundos a horas, como a carga de
um capacitor ao longo de alguns minutos, comparados com medições de
bancada. É mais simples que o osciloscópio do Analisador de sinais: sem
disparo e sem divisões, apenas a execução inteira desde o início, com eixos
em segundos, minutos ou horas e em volts.

- **Canais:** o CH1 mostra a tensão do pino 1+ em relação ao 1-, o CH2 a do
  2+ em relação ao 2-. Um canal cujo pino + não está ligado fica desligado;
  um cujo pino - não está ligado é medido em relação ao terra. Cada pino tem
  1 GΩ para o terra, como a entrada de um voltímetro.
- **Tamanho:** selecione o gráfico e arraste o canto inferior direito, ou
  ajuste **Largura** e **Altura** (unidades da grade). Ele não gira.
- **Eixo do tempo:** **Janela de tempo** é o tempo na largura do gráfico.
  **Eixo do tempo** *fixo* mostra de 0 até a janela (o traço para na borda
  direita); *rolante* mostra a última janela. **Unidade de tempo**
  *automática* escolhe segundos, minutos ou horas pela janela.
- **Escala vertical:** *automática* ajusta-se aos traços e referências
  visíveis; *manual* vai de **Mínimo** a **Máximo**.
- **Dados de referência:** no painel Propriedades, **Importar...** ao lado de
  *Referência do CH1* ou *Referência do CH2* lê um arquivo CSV de medições de
  bancada: escolha as colunas do tempo e do valor, a unidade de tempo
  (segundos, milissegundos, minutos, horas), um deslocamento do tempo para
  que o início da bancada coincida com o início da execução, e volts ou
  milivolts. Os campos podem ser separados por vírgulas, ponto e vírgula,
  tabulações ou espaços; com ponto e vírgula ou tabulação a vírgula decimal
  funciona (uma planilha salva em português). Linhas sem números (um
  cabeçalho) são ignoradas. Os dados ficam guardados no projeto, que abre em
  outro computador sem o arquivo; aparecem tracejados na cor do canal (com um
  círculo em cada ponto quando são poucos). **Limpar** os remove.
- **Registro:** o gráfico guarda a execução inteira com memória limitada:
  até 4096 passos de tempo, cada um com o primeiro, o menor, o maior e o
  último valor, que se juntam aos pares quando a execução cresce, de modo
  que uma hora custa o mesmo que um minuto. Ele continua após **Parar** e é
  apagado quando a próxima execução começa; não é salvo no projeto.
  **Exportar CSV...** o salva (uma linha por passo, cada canal interpolado
  naquele tempo) e **Exportar PNG...** salva o gráfico como imagem.
- Experimentos longos rodam mais rápido que o tempo real com uma velocidade
  maior (a caixa de velocidade): o exemplo 66
  carrega um capacitor com τ = 100 s em dez minutos a 10x. A automação ajusta
  as propriedades do gráfico com `component.set`; as redes medidas são lidas
  com `sim.read`.

## Analisador de sinais

**Janela > Analisador de sinais** (Ctrl+Shift+A) o abre numa janela
separada, que pode ficar em outro monitor. Ele tem três abas: Osciloscópio,
Lógico e UART. O seu botão **Pausar / Retomar** (F6) pausa a simulação sem
voltar ao esquemático.

### Pontas de prova

Pressione **P** e clique:

| Clique | Mede |
|---|---|
| Num fio | A tensão dele |
| Num pino de componente | A corrente que entra nesse pino |
| Shift+clique num pino | A tensão do pino |
| Alt+clique numa segunda rede | A última ponta de tensão em relação a essa rede (diferencial) |

As pontas de prova são salvas com o projeto. Para mover uma, arraste o seu
marcador com a ferramenta de seleção até outro fio ou pino: ela mantém a cor
e o canal (uma ponta de corrente precisa de um pino). Ctrl+Z desfaz a
movimentação.

### Osciloscópio

- **Base de tempo**, modo **Rolagem** ou **Disparado**. O modo Disparado tem
  fonte, nível e borda, e varredura Automático, Normal ou Único. O ponto de
  disparo é marcado com uma bandeira T e uma linha pontilhada; a tela mostra
  *Disparado em ...*, *Aguardando disparo* ou *Automático: sem disparo,
  correndo livre*.
- **Vertical:** escala por canal ou **Escala automática**, que põe o 0 V na
  mesma altura para todos os canais da mesma unidade (uma divisão acima da
  base quando os sinais são positivos), para que sejam lidos contra uma só
  referência. A escala de um canal começa como **Automático**: ajustada quando
  chegam dados, e ajustada de novo quando o sinal sai da tela; um canal ainda
  em 0 V usa a escala dos outros canais da sua unidade. Escolher uma escala ou
  deslocar o canal à mão a mantém; **Escala automática** torna todos os
  canais automáticos de novo. Um canal mantém as suas configurações na
  próxima execução. A borda esquerda
  mostra os volts por divisão do canal selecionado e um triângulo colorido
  no 0 V de cada canal; arraste um triângulo (ou gire a roda sobre a escala)
  para deslocar o canal, e clique duas vezes nele para centralizar o 0 V de
  novo.
- Os **Cursores** A e B mostram Δt, 1/Δt e os valores. A linha abaixo do
  gráfico mostra mínimo, máximo, média, RMS, pico a pico, frequência e ciclo
  de trabalho do canal selecionado.
- **Resultados transitórios** abrem como um registro completo: a roda aplica
  zoom no eixo do tempo, e arrastar move a vista. Com uma simulação
  interativa pausada, ou com a exibição parada, o mesmo vale para o histórico
  retido, no osciloscópio e nas faixas do Lógico: amplie uma transição para
  ver o seu detalhe. Executar de novo volta à exibição ao vivo.
- **Histórico guardado**: a linha abaixo das opções de disparo diz quanto
  cada canal guarda: as suas últimas 200 000 amostras em resolução completa
  (20 s com o passo padrão de 100 µs, 0,2 s com 1 µs). Com um passo curto, o
  gráfico desenha a parte mais antiga, até 25 s atrás, com o menor e o maior
  valor de cada 250 µs, como o modo de detecção de pico de um osciloscópio:
  a tela fica cheia e picos curtos continuam visíveis, mas ampliar essa parte
  não mostra mais detalhes. As medições, as faixas do Lógico, os canais com
  referência e o **Exportar CSV** usam só as amostras em resolução completa.
- **Exportar CSV** grava os canais visíveis (a primeira linha diz como os
  dados foram calculados); **Exportar PNG** salva o gráfico.

### Lógico

Os pinos do microcontrolador aparecem sozinhos como faixas quando mudam.
Marque ou desmarque qualquer pino ou canal de tensão na lista; os canais de
tensão leem 1 acima do **Limiar das pontas**. As faixas seguem a base de
tempo do osciloscópio, e os cursores A e B (compartilhados com o
osciloscópio) mostram as suas posições, a distância e a frequência. Passe o
mouse sobre uma borda para ver o instante exato; clique numa faixa para
listar as suas transições. **Exportar VCD...** grava as faixas marcadas para
o PulseView ou o GTKWave.

**Adicionar decodificador...** lê um protocolo a partir dos sinais e mostra o
que encontra em uma faixa própria, abaixo das outras, como faz um analisador
lógico:

| Protocolo | Sinais | A faixa mostra |
|---|---|---|
| **I2C** | SCL e SDA | `S` (start), `Sr` (start repetido), `P` (stop); o endereço com a direção e a confirmação (`50 W A`), depois cada byte (`3C A`); um byte que ninguém confirmou fica vermelho (`N`) |
| **SPI** | SCK e MOSI; MISO e a linha de seleção (ativa em nível baixo), se você as escolher | Uma caixa por palavra, `9F/EF` (MOSI/MISO). Modos 0 a 3, 8 a 32 bits, qualquer ordem de bits. Com linha de seleção, as palavras recomeçam quando ela fica ativa |
| **UART** | A linha TX ou RX | Uma caixa por quadro, `41 'A'`; `frame error` e `parity error` em vermelho. A taxa é encontrada pelo pulso mais curto, ou digitada; 5 a 9 bits de dados, paridade, linha com repouso em nível baixo |
| **1-Wire** | A linha DQ, como pino de uma placa | `Reset` para um reset com o pulso de presença dos dispositivos (`Reset (no presence)` em vermelho), depois os bytes, bit menos significativo primeiro: o comando de ROM com o nome (`CC Skip ROM`), os outros em hexadecimal (`44`, `BE`). As janelas de leitura e de escrita são iguais no fio, então um byte não diz quem o enviou. Depois de Search ROM, os oito bytes seguintes são a ROM que o mestre escolheu. Bits que uma pausa interrompe antes de formar um byte aparecem como vieram (`bit 0`: um mestre consultando o fim de uma conversão). Só velocidade padrão |

Escolha os sinais entre as faixas (os pinos não precisam estar visíveis como
faixas). Aproxime com a base de tempo, ou pause e use a roda do mouse, até o
texto caber nas caixas; uma caixa estreita mostra só o byte. Passe o mouse
sobre uma caixa para ver o texto e o instante. **Remover decodificadores**
tira todos. Os decodificadores leem os níveis dos pinos como a simulação os
tem, então também mostram o que um chip responde.
A faixa de uma ponta de tensão só muda uma vez por passo de tempo, grosseira
demais para as janelas de microssegundos do 1-Wire: decodifique o pino de uma
placa.
Eles ficam guardados com as configurações da janela e voltam na próxima
vez; um decodificador cujos sinais o circuito na tela não tem não mostra
faixa.

### UART

Escolha a porta (USART1 em PA9/PA10, USART2 em PA2/PA3, USART3 em
PB10/PB11) para ler o que o firmware imprime. Digite uma linha e pressione
Enter ou Enviar, com o fim de linha que preferir; as setas para cima e para
baixo trazem de volta as linhas já enviadas. **Marcas de tempo** começa
cada linha com o seu tempo simulado.

## Microcontrolador

1. Insira **Blue Pill (STM32F103C8)**, da categoria Microcontroladores, e
   ligue um dos seus pinos **G** ao terra.
2. Em Propriedades, **Procurar...** escolhe o firmware: um `.elf` compilado
   para o STM32F103C8, por exemplo pelo STM32CubeIDE (projetos HAL com a
   `SystemClock_Config()` gerada rodam sem alterações). O caminho é guardado
   em relação ao projeto. **Recarregar** usa um arquivo recompilado e
   reinicia uma simulação em execução.
3. **F5** inicia o firmware no emulador de STM32 do próprio SimNodus.

Durante a execução, cada pino GPIO mostra o seu estado: vermelho = saída em
nível alto, azul = saída em nível baixo, contorno pontilhado = função
alternativa, vazado = entrada (a borda fica vermelha quando lê 1). O LED de
PC13 acende quando PC13 está em nível baixo; clique em **RESET** para
reiniciar o firmware.

- As saídas acionam o circuito como pinos reais: push-pull de 3,3 V ou 0 V
  atrás de cerca de 40 Ω; open-drain só puxa para baixo; os pull-ups e
  pull-downs são de 40 kΩ.
- As entradas leem 1 acima de 1,83 V e 0 abaixo de 1,16 V (Schmitt
  trigger).
- Suportados: GPIO, EXTI, USART1-3, SPI1/2 e I2C1/2 (mestre), TIM1-TIM4
  (PWM, comparação de saída, captura de entrada), ADC1/2, DMA1, SysTick, a
  árvore de clock até 72 MHz, os watchdogs independente e de janela, o RTC
  com os seus registradores de backup e o CRC. Duas placas podem se
  comunicar pelos seus pinos seriais.
- **Depuração:** marque **Simular > Depurar firmware com GDB (porta 3333)**,
  pressione F5 e conecte o STM32CubeIDE ou o arm-none-eabi-gdb a
  `localhost:3333`. Enquanto o firmware está parado num breakpoint, o
  circuito fica parado.

**Janela > Visualizador de memória** (Ctrl+Shift+M) mostra, carrega e salva
o conteúdo dos chips de memória (a EEPROM 24C02, ROM e RAM), ao vivo durante
a execução ([detalhes](MICROCONTROLLER.md#visualizador-de-memória)).
**Janela > Visualizador de registradores** (Ctrl+Shift+R) mostra os
registradores dos periféricos do microcontrolador e seus campos pelo nome
durante a execução ([detalhes](MICROCONTROLLER.md#visualizador-de-registradores)).

Instruções passo a passo, a lista completa de periféricos e todas as
diferenças em relação a uma placa real estão em
[MICROCONTROLLER.md](MICROCONTROLLER.md).

## Arquivos, exemplos e aulas

- Os projetos são arquivos `.snx`: Arquivo > Salvar (Ctrl+S), Salvar como
  (Ctrl+Shift+S), Abrir (Ctrl+O), Abrir recente. Ao salvar, a versão
  anterior é mantida como `.snx.bak`.
- **Arquivo > Salvar com firmware...** também copia os arquivos que o
  projeto usa (o `.elf` de cada placa, arquivos de conteúdo de memórias)
  para uma pasta `<projeto>_files` ao lado do `.snx` e faz as peças
  apontarem para as cópias. Copie o projeto junto com essa pasta e ele abre
  e roda em outro computador (o projeto de um aluno no PC do professor).
- Alterações não salvas são gravadas num **arquivo de recuperação** a cada
  minuto. Se o SimNodus fechar inesperadamente, a próxima abertura oferece
  recuperá-las.
- **Arquivo > Exportar diagrama...** salva o esquemático como imagem PNG
  (de 100 % a 400 %) ou desenho SVG, com fundo claro ou escuro qualquer que
  seja o tema da janela, para documentos e slides. A seleção e a grade
  ficam de fora; um circuito em execução é exportado como aparece (LEDs
  acesos, valores, displays).
- **Arquivo > Exemplos** abre os circuitos incluídos como cópias sem título,
  então os originais ficam inalterados. Eles ficam agrupados em submenus:
  Circuitos analógicos, Lógica digital, Blue Pill (STM32F103), Motores e
  energia, ESP32-C3, AVR e Arduino, STM32F407 (pastas de `examples/`). A
  [lista de exemplos](../../../examples/README.md) diz o que cada um mostra e
  o que experimentar: circuitos analógicos básicos (01-06), firmware para a
  Blue Pill (07-09, 12-15), lógica e barramentos (17, 18), tipos de diodo
  (19), blocos (20), um contador (21), reguladores (22), um contador de 7
  segmentos (23), o RTC com um watchdog (24), um registrador de deslocamento
  74HC595 (25), uma matriz de LEDs 8x8 num MAX7219 via SPI (26), três chips
  I2C (27), um LCD 16x2 atrás de um PCF8574 (28), fontes ajustáveis e
  controladas (29), um teclado (30), conversores A/D e D/A (31), uma ROM
  (32) e uma RAM (33), um timer 555 (34), um subcircuito de fabricante (35),
  sensores (36), chips lógicos em encapsulamento DIP (37), um OLED com
  sensores I2C (38), chips SPI e o HX711 (39), sensores de um fio
  temporizados e uma fita WS2812B (40), motores (41), buzzers (42),
  componentes de automação de 24 V (43), uma Blue Pill na porta serial do
  computador (44), a placa ESP32-C3 (45, 46 com chips I2C, 47 com chips SPI
  e 48 com uma fita WS2812B; experimental) e o ATmega8 (50 serial e EEPROM,
  51 cristal de 16 MHz, 52 ADC e PWM, 53 chips I2C e SPI, 54 relógio de
  tempo real em power-save) e o ATmega328P (55 serial e o sensor de
  temperatura, 56 quatro saídas PWM e o disparo automático do ADC, 57
  power-down acordado pelo watchdog e por uma mudança de pino;
  experimental) o Arduino UNO (58, serial e gravação; experimental) e o ATmega32 (59,
  JTAG, INT2 e o ADC diferencial; experimental), entradas digitais e teclas
  (72), optoacopladores (74), a RAM 16x4 com entradas e saídas digitais
  (75) e quatro circuitos que comparam os motores analógicos na lógica:
  uma cadeia de portas com uma borda rápida (76), um flip-flop e um
  contador acionados por um botão (77), dois temporizadores 555, um com a
  tensão de controle e outro monoestável (78), e um transceptor de
  barramento 74HC245 (79).
- As **aulas** 1-3 (exemplos 10, 11 e 16) vêm com notas em
  `examples/lessons/`: objetivos, passos e as observações esperadas. Os
  fontes dos seus firmwares estão em `examples/firmware/`.
- Projetos que contêm blocos são salvos no formato versão 2, que o SimNodus
  0.3 não consegue abrir; os demais projetos continuam legíveis pela 0.3.

## Preferências

| Menu | Configuração |
|---|---|
| Exibir > Tema | Sistema (segue o Windows, padrão), Claro ou Escuro; aplicado na hora |
| Ferramentas > Idioma | Idioma do sistema (padrão), English ou Português (Brasil); vale a partir da próxima abertura |
| Ferramentas > Pastas de modelos... | Pastas com os seus arquivos de modelo `.lib` |
| Ferramentas > Verificar motor de simulação | Carrega o motor analógico e resolve um circuito de referência |
| Ferramentas > Permitir controle externo | Agentes de IA e scripts neste computador podem editar e executar o circuito nesta janela (`simnodus-cli connect`, veja AUTOMATION.md); desligado a cada abertura |
| Exibir > Componentes / Propriedades / Mensagens | Mostra ou oculta os painéis (Ctrl+1/2/3); a disposição é lembrada |

## Linha de comando

| Comando | Efeito |
|---|---|
| `simnodus.exe FILE.snx` | Abre um projeto |
| `simnodus.exe FILE.snx --run` | Abre e inicia a simulação |
| `simnodus.exe --control` | Inicia com o controle externo ligado (Ferramentas > Permitir controle externo) |
| `simnodus.exe --scale 1.5` | Amplia toda a interface, ícones incluídos (para uma gravação vista num celular) |
| `simnodus-cli.exe mcp [--window]` | Servidor MCP para agentes de IA como o Claude Code ou o Codex (veja AUTOMATION.md) |
| `simnodus.exe --check-engine` | Carrega o ngspice e resolve um circuito de referência |
| `simnodus.exe --check-mcu-engine` | Executa `blink.elf` no emulador do microcontrolador |
| `simnodus.exe --smoke-test` | Abre as janelas, executa as verificações internas e sai |
| `simnodus.exe --settings FILE` | Usa FILE em vez das configurações do usuário |
| `simnodus-cli.exe ...` | O SimNodus sem janela, para agentes de IA e scripts: monta, verifica, simula e mede circuitos com comandos JSON (veja AUTOMATION.md) |

## Solução de problemas

| Problema | O que fazer |
|---|---|
| A execução não começa | Leia o painel Mensagens: normalmente falta o terra, há um pino desligado ou um valor inválido. Clique duas vezes na mensagem para encontrar o componente |
| O motor informa que o circuito não convergiu | Procure nós flutuantes (um capacitor sozinho entre duas redes, uma porta sem caminho para o terra), fontes ideais em paralelo ou uma chave pondo uma fonte em curto. Experimente um passo de tempo máximo menor |
| A barra de status mostra uma velocidade abaixo de 1x | O circuito exige mais cálculo do que o tempo real permite. Use um passo de 100 µs ou maior, desligue *Bordas exatas do microcontrolador* se não precisar dela, ou reduza a velocidade |
| Um PWM parece uma rampa ou um quadro UART não aparece no osciloscópio | As bordas são calculadas pela média no passo de tempo: ligue *Bordas exatas do microcontrolador*, use um passo de 10 µs ou olhe a aba Lógico |
| O firmware não faz nada | Verifique se um pino G está no terra, se o ELF foi compilado para o STM32F103C8 e se o painel Mensagens aponta periféricos não suportados |
| A placa fica esperando para sempre | *Depurar firmware com GDB* está marcado: conecte um depurador ou desmarque a opção |
| Falta um modelo da minha pasta | Verifique Ferramentas > Pastas de modelos e o painel Mensagens; o modelo precisa corresponder ao tipo do componente (um modelo de diodo num diodo) |
| O motor não é encontrado ou "parou inesperadamente" | Ferramentas > Verificar motor de simulação; reinstale se `simnodus-engine.exe` ou a pasta `ngspice` ao lado de `simnodus.exe` estiver faltando. Se um circuito para o motor toda vez, por favor relate o problema enviando o arquivo do projeto |

## Limitações conhecidas

O SimNodus é uma ferramenta de ensino. Estes limites são conhecidos e
declarados para que os resultados sejam lidos corretamente.

### Simulação de circuitos

- Os modelos de dispositivos são aproximações de valores típicos, não
  reproduções exatas das folhas de dados. Chaves abertas valem 10^15 Ω, o
  voltímetro tem entrada de 1 GΩ e o amperímetro é ideal; os LEDs não têm
  limite de corrente, então um LED sem resistor consome uma corrente
  irreal.
- Execuções interativas no ngspice são calculadas em segmentos (1 s por
  padrão). As tensões dos capacitores e as correntes dos indutores são preservadas,
  assim como as tensões dos nós ligados só a semicondutores, resistores,
  capacitores e chaves (a base de um transistor atrás de uma chave aberta).
  A carga das junções em nós com um indutor, uma fonte ou um subcircuito não
  passa de um segmento para o seguinte, então um pequeno degrau pode aparecer
  uma vez por segmento em circuitos que dependem dela.
- Eventos (um clique, uma chave, uma borda do firmware) são resolvidos no
  passo de tempo máximo, a menos que *Bordas exatas do microcontrolador*
  esteja ligada.
- No Windows, o acompanhamento do tempo real pode atrasar até cerca de 25 ms
  (granularidade do temporizador); o tempo simulado em si não é afetado.
- Não há análise CA (varredura em frequência), de ruído nem FFT; use os
  modos transitório e interativo.
- Portas lógicas, flip-flops e contadores são modelos comportamentais com
  alimentação oculta, não modelos em nível de transistor de um chip 74HC.

### Microcontrolador

- A Blue Pill (STM32F103C8), o ATmega8 e o ATmega8A e, experimentais, o
  ATmega328P e o ATmega328, o ATmega32 e o ATmega32A, o Arduino UNO e a
  ESP32-C3-DevKitM-1 (ainda não comparados com um chip ou uma placa real; o
  Wi-Fi dela é experimental, veja a seção *Wi-Fi* do guia de
  microcontroladores). Todos podem ser depurados com o GDB.
- Ainda não simulados: modos escravo de SPI e I2C, CAN, USB; modos encoder
  e alinhado ao centro dos timers, tempo morto e break; conversões do ADC
  disparadas por timer ou EXTI, modos dual e descontínuo. O painel
  Mensagens avisa quando o firmware usa um dos recursos com suporte parcial.
- Uma instrução por ciclo de clock: laços de espera ocupada rodam mais
  rápido que na placa; código temporizado com SysTick, timers ou
  `HAL_Delay()` fica correto. Os periféricos funcionam mesmo que o
  respectivo clock enable nunca tenha sido ligado.
- Firmware e circuito são acoplados a cada 100 µs: mudanças no circuito
  chegam ao firmware com até 0,1 ms de atraso, e o ADC lê a tensão do pino
  de 0,1–0,2 ms antes do instante da amostra.
- Bordas exatas do microcontrolador custam velocidade (cerca de 0,8x–2,9x o
  tempo real com passo de 100 µs; cerca de 0,2x a 10 µs com um PWM de
  10 kHz, num notebook de 2026).
- Na velocidade máxima, num notebook de 2026, a maioria dos exemplos roda
  de 1,5x a 50x o tempo real, mas quatro ficam perto ou abaixo dele: 26
  (matriz de LEDs, 64 LEDs multiplexados) cerca de 0,4x, 24 (RTC e watchdog)
  e 15 (ADC + DMA com HAL) cerca de 1x (firmware ocupado a 72 MHz), 23
  (contador de 7 segmentos) 1,2x; 44 com `loopback` cerca de 0,7x, pois o
  firmware ecoa o próprio texto sem fim (com um programa de terminal, não).
  Em PCs mais lentos eles mostram uma
  velocidade abaixo de 1x: os resultados continuam certos, só mais lentos.
- A recepção (RX) da USART pelo pino precisa de bordas exatas ou de um bit
  com pelo menos quatro passos de tempo (2400 baud ou menos a 100 µs); um
  byte recebido chega ao firmware cerca de 0,4 ms depois do seu stop bit.
- O modo transitório não executa microcontroladores: use o modo interativo.
- Chips para microcontroladores só funcionam junto com uma placa e leem os
  níveis digitalmente (um chip de 5 V aceita níveis altos de 3,3 V; o painel
  Mensagens avisa quando o datasheet pede mais, como os 3,5 V do MAX7219 e do
  WS2812B em 5 V); os seus
  pinos em redes sem pino de placa leem o circuito com até 0,1 ms de atraso.

### Aplicativo

- Por enquanto, só Windows; um pacote para Linux está planejado (o código
  compila no Linux).
- A simulação roda num programa separado (`simnodus-engine`): se ele falhar,
  a execução para com uma mensagem, e o SimNodus e o seu projeto continuam
  abertos; pressione F5 para executar de novo.
- Os resistores usam o retângulo IEC; uma variante em zigue-zague ANSI e um
  editor de símbolos ainda não estão disponíveis.

## Comunidade e ajuda

Dúvidas, circuitos para compartilhar, relatos de erros e ideias são
bem-vindos no [servidor do SimNodus no Discord](https://discord.gg/AsjGNtMnef), em português ou em
inglês, e há tutoriais em vídeo no [canal do SimNodus no YouTube](https://www.youtube.com/@SimNodus). Erros reproduzíveis também podem ser relatados como
[issues no GitHub](https://github.com/RicardoKers/SimNodus/issues); anexe o projeto `.snx` (Arquivo > Salvar com
firmware inclui o firmware) e as mensagens.
