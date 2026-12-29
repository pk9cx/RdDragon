// The legacy Lunar supervisor sends localized text instead of status codes.
// Translate its known responses here, keeping user-provided pack names intact.
string supervisorMessage(const string &message) {
    if (message.find("Minecraft is loading.") != string::npos)
        return "Minecraft is loading. Wait 11 seconds from launch before restarting.";
    if (message.empty())
        return {};
    constexpr std::string_view imported = "Disponível no Shader Loader. ";
    if (message.rfind(imported, 0) == 0)
        return "Available in Shader Loader. " + message.substr(imported.size());
    if (message.rfind("Shader selecionada.", 0) == 0)
        return {}; // The active shader and variant already appear above the list.
    static constexpr std::pair<std::string_view, const char *> messages[] = {
        {"Catálogo muito grande", "Too many packs to display in RdDragon."},
        {"Não foi possível ler a seleção", "Could not read the selection."},
        {"Reinício indisponível", "Restart unavailable in this session."},
        {"Aguarde o fim do carregamento", "Wait for the title screen to finish loading."},
        {"Mundo em uso", "Save and return to the title screen before restarting."},
        {"Pedido de outra sessão", "Ignored a request from another session."},
        {"O jogo já estava fechando", "Minecraft was already closing."},
        {"Selecione uma alteração", "Choose a change before restarting."},
        {"A lista mudou", "The list changed. Select the shader again."},
        {"Reiniciando o Minecraft", "Restarting Minecraft. Wait for the new window."},
        {"Escolha um arquivo", "Choose a .mcpack or .zip file in the file picker."},
        {"Troca cancelada", "Change canceled. Selection unchanged."},
        {"Shader não encontrada", "Shader not found. Refresh the list."},
        {"Variante inválida", "Invalid variant."},
        {"Essa variante já está ativa", "This variant is already active. Combinations preserved."},
        {"Não há uma seleção anterior", "No previous selection to restore."},
        {"Operação desconhecida", "Unknown action."},
        {"Importação cancelada ao fechar", "Import canceled when Minecraft closed."},
        {"Importação cancelada", "Import canceled."},
        {"O pacote instalado não contém", "No compatible RenderDragon materials for Android."},
        {"Sem materiais RenderDragon", "No compatible RenderDragon materials for Android."},
        {"Recursos globais alterados", "Global Resources changed. Select the shader again."},
        {"Inicialização de recursos incompleta",
         "Resource initialization incomplete. Reopen Minecraft and try again."},
        {"Seleção anterior restaurada", "Previous selection restored."},
        {"Shaders desativadas", "Shaders disabled."},
        {"Shader ou variante não está", "Shader or variant no longer available."},
        {"Minecraft encerrou com código", "Minecraft exited with an error. No changes applied."},
        {"já está instalado", "This pack is already installed."},
        {"Tempo de seleção encerrado", "File selection timed out. Open Import RD again."},
        {"Falha ao importar", "Could not import the pack. Check the file and try again."},
        {"Erro no pedido", "Could not process the request. Check the supervisor log."},
        {"Falha ao aplicar", "Could not apply the change. Check the supervisor log."},
    };
    for (const auto &[key, text] : messages)
        if (message.find(key) != string::npos)
            return text;
    return message;
}
